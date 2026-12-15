#include "songitems.hh"

#include "unicode.hh"
#include "libxml++.hh"

#include <unicode/unistr.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace {
    /// The text case-folded, the form in which names that differ only in case are the same: "ABBA" and "Abba" both
    /// give "abba", "Straße" and "STRASSE" both give "strasse". Folding is not lower-casing, which leaves "ß" as it is.
    /// UnicodeUtil::caseEqual(a, b, true) compares UnicodeString::fromUTF8 of each with caseCompare(U_FOLD_CASE_DEFAULT),
    /// which ICU defines as comparing their foldCase(): two names it calls equal always have the same key here
    std::string foldKey(std::string const& text) {
        std::string key;
        icu::UnicodeString::fromUTF8(text).foldCase(U_FOLD_CASE_DEFAULT).toUTF8String(key);
        return key;
    }

    std::pair<std::string, std::string> nameKey(std::string const& artist, std::string const& title) {
        return { foldKey(artist), foldKey(title) };
    }
}

void SongItems::load(xmlpp::NodeSet const& n) {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    for (auto const& elem : n) {
        xmlpp::Element& element = dynamic_cast<xmlpp::Element&>(*elem);

        xmlpp::Attribute* a_id = element.get_attribute("id");
        if (!a_id)
            throw SongItemsException("No attribute id");

        xmlpp::Attribute* a_artist = element.get_attribute("artist");
        if (!a_artist)
            throw SongItemsException("No attribute artist");

        xmlpp::Attribute* a_title = element.get_attribute("title");
        if (!a_title)
            throw SongItemsException("No attribute title");

        auto a_broken = element.get_attribute("broken");
        auto const broken = (a_broken && a_broken->get_value() == "true");

        addSongItem(a_artist->get_value(), a_title->get_value(), broken, static_cast<SongId>(std::stoul(a_id->get_value())));
    }
}

void SongItems::save(xmlpp::Element* songs) {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    for (auto const& song : m_songs) {
        xmlpp::Element* element = xmlpp::add_child_element(songs, "song");
        element->set_attribute("id", std::to_string(song.id));
        element->set_attribute("artist", song.artist);
        element->set_attribute("title", song.title);
		element->set_attribute("broken", song.isBroken() ? "true" : "false");
    }
}

SongId SongItems::addSongItem(std::string const& artist, std::string const& title, bool broken, std::optional<SongId> _id) {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    SongItem si;
    si.id = _id ? *_id : assign_id_internal();
    si.artist = artist;
    si.title = title;
    si.setBroken(broken);
    std::pair<songs_t::iterator, bool> ret = m_songs.insert(si);
    if (!ret.second)
    {
        si.id = assign_id_internal();
        m_songs.insert(si); // now do the insert with the fresh id
    }
    index(si);
    return si.id;
}

void SongItems::addSong(SongPtr song) {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    SongItem si;
    // Do NOT use .value_or() here; it gets evaluated and addSongItem() runs regardless of whether we have a value, which results in duplicate entries in the database.
    auto val = lookup(song);
    si.id = val ? val.value() : (addSongItem(song->artist, song->title));;
    auto it = m_songs.find(si);
    if (it == m_songs.end())
        throw SongItemsException("Cant find song which was added just before");
    // it->song.reset(song); // does not work, it is a read only structure...

    // fill up the rest of the information
    // The name of the song replaces the sorting form that an older version saved
    si.artist = song->artist;
    si.title = song->title;
    si.setBroken(it->isBroken());
    si.setSong(song);

    unindex(*it);
    m_songs.erase(it);
    m_songs.insert(si);
    index(si);
}

namespace {
    bool sameText(std::string const& lhs, std::string const& rhs) {
        // This is not always really correct but in most cases these inputs should have been normalized into unicode at one point during their life time.
        if (lhs.length() != rhs.length()) return false;
        return UnicodeUtil::caseEqual(lhs, rhs, true);
    }
}

std::optional<SongId> SongItems::lookup(Song const& song) const {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    if (auto const id = findByName(song.artist, song.title)) return id;
    // A database saved by an older version holds the sorting form of game/sorting_ignore. It is found only as long as
    // that setting is unchanged, and addSong() then replaces it with the name of the song.
    return findByName(song.collateByArtistOnly, song.collateByTitleOnly);
}

std::optional<SongId> SongItems::findByName(std::string const& artist, std::string const& title) const {
    auto const found = m_byName.find(nameKey(artist, title));
    if (found == m_byName.end()) return std::nullopt;
    // In id order, so that the item with the lowest id wins
    for (SongId id: found->second) {
        auto const it = find(id);
        if (it != m_songs.end() && sameText(artist, it->artist) && sameText(title, it->title)) return id;
    }
    return std::nullopt;
}

namespace {
    /// Sorts a name with game/sorting_ignore until it no longer changes, which is where the sorting of #992 ended up.
    /// Gives the sorted name and the number of sorts that still changed it.
    std::pair<std::string, unsigned> sortedForGood(std::string name) {
        unsigned sorts = 0;
        for (; sorts < 16; ++sorts) {
            songMetadata collateInfo{ {"name", name} };
            UnicodeUtil::collate(collateInfo);
            if (collateInfo["name"] == name) break;
            name = collateInfo["name"];
        }
        return { UnicodeUtil::toLower(name), sorts };
    }
}

std::map<SongId, SongId> SongItems::mergeDuplicates() {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    struct Duplicate {
        SongId id;
        unsigned sortsLeft; ///< how many more sorts the artist and title of this item would take
    };
    std::map<std::pair<std::string, std::string>, std::vector<Duplicate>> groups;
    for (auto const& item: m_songs) {
        auto const [artist, artistSorts] = sortedForGood(item.artist);
        auto const [title, titleSorts] = sortedForGood(item.title);
        groups[{artist, title}].push_back({item.id, artistSorts + titleSorts});
    }

    std::map<SongId, SongId> merged;
    for (auto const& [name, items]: groups) {
        if (items.size() < 2) continue;
        // The song is found by its name or by its sorting form, which is that name sorted once. Each start of an older
        // version sorted the saved items once more, and they were never found again: "The A Team" became "A Team,The",
        // then "Team,The,A". So the item the song is found by is the one that is the least sorted: the one with the most
        // sorts left. A name can start with several ignored words ("La La La Love Song"), so an item that is never found
        // can still change when sorted. Among equals, lookup() finds the lowest id, which comes first.
        auto const keep = std::max_element(items.begin(), items.end(), [](Duplicate const& a, Duplicate const& b) {
            return a.sortsLeft < b.sortsLeft;
        })->id;
        for (auto const& item: items) {
            if (item.id == keep) continue;
            merged[item.id] = keep;
            auto const it = find(item.id);
            unindex(*it);
            m_songs.erase(it);
        }
    }
    return merged;
}

SongId SongItems::getSongId(SongPtr const& song) const {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    if (!song) {
        // Not in the index: the first item that has no song yet
        auto const it = std::find_if(m_songs.begin(), m_songs.end(), [](auto const& item) { return !item.getSong(); });
        if (it == m_songs.end())
            throw std::logic_error("SongItems::getSongId: Did not find an item matching to song!");
        return it->id;
    }
    auto const found = m_bySong.find(song.get());
    if (found == m_bySong.end())
        throw std::logic_error("SongItems::getSongId: Did not find an item matching to song!");

    return *found->second.begin();  // The lowest id, as a search in id order would find
}

SongPtr SongItems::getSong(SongId id) const
{
    std::lock_guard<std::recursive_mutex> l(m_mutex);
	auto const it = find(id);

	if (it == m_songs.end())
		return {};
		
	return it->getSong();
}

std::optional<std::string> SongItems::lookup(const SongId& id) const {
    std::lock_guard<std::recursive_mutex> l(m_mutex);
    auto it = find(id);
    if (it == m_songs.end())
        return std::nullopt;
    if (!it->getSong())
        return it->artist + " - " + it->title;
    return it->getSong()->artist + " - " + it->getSong()->title;
}

SongId SongItems::assign_id_internal() const {
    // use the last one with highest id: the set is ordered by id
    if (!m_songs.empty())
        return m_songs.rbegin()->id + 1;
    return 0; // empty set
}

SongItems::songs_t::const_iterator SongItems::find(SongId id) const {
    SongItem si;
    si.id = id;
    return m_songs.find(si);
}

void SongItems::index(SongItem const& item) {
    m_byName[nameKey(item.artist, item.title)].insert(item.id);
    if (auto const song = item.getSong()) m_bySong[song.get()].insert(item.id);
}

void SongItems::unindex(SongItem const& item) {
    auto const byName = m_byName.find(nameKey(item.artist, item.title));
    if (byName != m_byName.end()) {
        byName->second.erase(item.id);
        if (byName->second.empty()) m_byName.erase(byName);
    }
    if (auto const song = item.getSong()) {
        auto const bySong = m_bySong.find(song.get());
        if (bySong != m_bySong.end()) {
            bySong->second.erase(item.id);
            if (bySong->second.empty()) m_bySong.erase(bySong);
        }
    }
}

void SongItems::reindex() {
    m_byName.clear();
    m_bySong.clear();
    for (auto const& item: m_songs) index(item);
}


std::shared_ptr<Song> SongItem::getSong() const {
    return m_song;
}

void SongItem::setSong(std::shared_ptr<Song> song) {
    if (song)
        song->setBroken(m_broken);

    m_song = song;
}

bool SongItem::isBroken() const {
    if (m_song)
        return m_song->isBroken();

    return m_broken;
}

void SongItem::setBroken(bool broken) {
    if (m_song)
        m_song->setBroken(broken);

    m_broken = broken;
}
