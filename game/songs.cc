#include "songs.hh"

#include "attachedpicture.hh"
#include "configuration.hh"
#include "database.hh"
#include "fs.hh"
#include "i18n.hh"
#include "json.hh"
#include "libxml++.hh"
#include "log.hh"
#include "platform.hh"
#include "profiler.hh"
#include "song.hh"
#include "songcache.hh"

#include "songorder/artist_song_order.hh"
#include "songorder/creator_song_order.hh"
#include "songorder/edition_song_order.hh"
#include "songorder/file_time_song_order.hh"
#include "songorder/genre_song_order.hh"
#include "songorder/language_song_order.hh"
#include "songorder/most_sung_song_order.hh"
#include "songorder/name_song_order.hh"
#include "songorder/path_song_order.hh"
#include "songorder/random_song_order.hh"
#include "songorder/score_song_order.hh"

#include <fmt/format.h>
#include <unicode/stsearch.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <regex>
#include <stdexcept>

namespace {
	void initializeSongOrders(Songs& songs) {
		songs.addSongOrder(std::make_shared<RandomSongOrder>());
		songs.addSongOrder(std::make_shared<NameSongOrder>());
		songs.addSongOrder(std::make_shared<ArtistSongOrder>());
		songs.addSongOrder(std::make_shared<EditionSongOrder>());
		songs.addSongOrder(std::make_shared<GenreSongOrder>());
		songs.addSongOrder(std::make_shared<PathSongOrder>());
		songs.addSongOrder(std::make_shared<LanguageSongOrder>());
		songs.addSongOrder(std::make_shared<ScoreSongOrder>());
		songs.addSongOrder(std::make_shared<MostSungSongOrder>());
		songs.addSongOrder(std::make_shared<FileTimeSongOrder>());
		songs.addSongOrder(std::make_shared<CreatorSongOrder>());
	}
}

Songs::Songs(Database & database, std::string const& songlist)
 : m_songlist(songlist),  m_database(database) {
	m_updateTimer.setTarget(getInf()); // Using this as a simple timer counting seconds

	initializeSongOrders(*this);

	m_order = Cycle<unsigned short>(config["songs/sort-order"].ui(), static_cast<unsigned short>(m_songOrders.size() - 1));

	reload();
}

Songs::~Songs() {
	m_loading = false; // Terminate song loading if currently in progress
	m_thread->join();
}

void Songs::reload() {
	if (m_loading) return;
	if (doneLoading == true) {
		doneLoading = false;
		displayedAlert = false;
	}
	// Run loading thread
	m_loading = true;
	if (m_thread) m_thread->join();
	m_thread = std::make_unique<std::thread>([this]{ reload_internal(); });
}

// Not songs.json, which older versions use: they read the root as an array, and given this file 1.3.1 would terminate
const std::string SONGS_CACHE_JSON_FILE = "songcache.json";

void Songs::reload_internal() {
	{
		std::unique_lock<std::shared_mutex> l(m_mutex);
		m_songs.clear();
		m_dirty = true;
	}
	// An exception escaping this thread would terminate the program
	try {
		SpdLogger::notice(LogSystem::SONGCACHE, "Reading song cache file...");
		Profiler prof("songloader");

		fs::path const cacheFile = PathCache::getCacheDir() / SONGS_CACHE_JSON_FILE;
		auto const cache = SongCache::load(cacheFile);

		prof("load-cache");
		SpdLogger::notice(LogSystem::SONGCACHE, "Finished reading the song cache ({} songs). Will now check songs on disk to update it if necessary.", cache.songs.size());

		Paths systemSongs = PathCache::getPathsConfig("paths/system-songs");
		Paths paths = PathCache::getPathsConfig("paths/songs");
		paths.insert(paths.begin(), systemSongs.begin(), systemSongs.end());

		// Cache entries of the songs found, made as each is found: once in m_songs, the UI thread may change a song
		auto cacheEntries = nlohmann::json::array();
		auto failureEntries = nlohmann::json::array();  // Files rejected by the parser
		for (auto it = paths.begin(); m_loading && it != paths.end(); ++it) { //loop through stored directories from config
			std::string msg{fmt::format("Scanning directory={}.", *it)};
			try {
				if (!fs::is_directory(*it)) {
					SpdLogger::info(LogSystem::SONGS, "Not scanning directory={} (no such directory).", *it);
					continue;
				}
				size_t count = loadedSongs();
				reload_internal(*it, cache, cacheEntries, failureEntries);
				size_t diff = loadedSongs() - count;
				if (diff > 0 && m_loading) {
					fmt::format_to(std::back_inserter(msg), "\n{}Loaded {} songs.", SpdLogger::newLineDec, diff);
					SpdLogger::info(LogSystem::SONGS, msg);
				}
			} catch (std::exception& e) {
				fmt::format_to(std::back_inserter(msg), "\n{}Error scanning folder. Exception={}", SpdLogger::newLineDec, e.what());
				SpdLogger::error(LogSystem::SONGS, msg);
			}
		}
		prof("build-list");

		bool const completed = m_loading;  // False if the scan was cut short (exiting)
		if (completed) dumpSongs_internal(cacheEntries); // Dump the songlist to file (if requested)
		m_loading = false;
		SpdLogger::notice(LogSystem::SONGS, "Done. Loaded {} songs.", loadedSongs());
		if (completed) {
			// A partial scan would drop the songs it did not reach from the cache
			SongCache::save(cacheFile, std::move(cacheEntries), std::move(failureEntries));
			SpdLogger::notice(LogSystem::SONGS, "Done updating cache.");
		}
	} catch (std::exception const& e) {
		SpdLogger::error(LogSystem::SONGS, "Loading songs failed. Exception={}", e.what());
	}
	m_loading = false;
	doneLoading = true;
}

void Songs::reload_internal(fs::path const& parent, SongCache::Contents const& cache, nlohmann::json& cacheEntries, nlohmann::json& failureEntries) {
	try {
		std::regex expression(R"((\.txt|^song\.ini|^notes\.xml|\.sm)$)", std::regex_constants::icase);
		std::regex ignoredFiles("^(\\._.*|\\.\\#.*)$");  // skip MacOS meta, common backup files
		if (fs::is_empty(parent)) {
			SpdLogger::notice(LogSystem::SONGS, "Empty directory={}, skipping from song search.", parent);
			return;
		}
		auto iterator = fs::recursive_directory_iterator(parent, fs::directory_options::follow_directory_symlink);
		auto maxDepth = iterator.depth() + 10;
		for (; iterator != fs::recursive_directory_iterator(); ++iterator) { //loop through files
			auto const& dir = *iterator;
			if (!m_loading) return; // early return in case scanning is long and user wants to exit quickly
			if (dir.is_directory()) {
				// Don't descend any deeper: skipping only the files would still walk cyclic symlinks forever
				if (iterator.depth() >= maxDepth) {
					SpdLogger::info(LogSystem::SONGS, ">>> Not scanning for songs on {}, maximum depth reached (possibly due to cyclic symlinks.)", dir.path());
					iterator.disable_recursion_pending();
				}
				continue;
			}
			fs::path p = dir.path();
			if (!regex_search(p.filename().string(), expression)) {
				continue; //if the folder does not contain any of the requested files, ignore it
			}
			if ( regex_search(p.filename().string(), ignoredFiles)) {
				SpdLogger::debug(LogSystem::SONGS, "Ignoring metadata/backup file {}", p.filename().string());
				continue; // skip trying to load these files (which causes an exception log)
			}
			if (auto const failure = cache.failures.find(p); failure != cache.failures.end() && failure->second.isCurrent(p)) {
				SpdLogger::info(LogSystem::SONGS, "Skipping file={}, which could not be loaded last time and has not changed since. Error={}", p, failure->second.error);
				failureEntries.push_back(failure->second.toJson(p));
				continue;
			}
			// Before parsing, so that a file changed during the parse is not taken as unchanged next time
			auto const mtime = lastWriteTime(p);
			auto const folderMtime = lastWriteTime(p.parent_path());
			try { //found song file, make a new song with it.
				auto song = std::shared_ptr<Song>{};
				auto match = cache.songs.find(p);
				if (match == cache.songs.end()) {
					SpdLogger::info(LogSystem::SONGS, "Found song={}, which was not present in the cache.", p);
				}
				else if (match->second->cacheIsCurrent()) {
					song = match->second;
				}
				else {
					SpdLogger::info(LogSystem::SONGS, "Song={} or its folder has been modified on disk, re-reading.", p);
				}
				if (!song) song = std::make_shared<Song>(p.parent_path(), p);
				cacheEntries.push_back(song->toCacheJson());  // Before the UI thread can see the song
				std::unique_lock<std::shared_mutex> l(m_mutex);
				m_songs.emplace_back(song); //put it in the database, if found twice will appear in double
				m_database.addSong(song);
				m_dirty = true;
			} catch (SongParserException const& e) {
				SpdLogger::warn(LogSystem::SONGS, "{}", e);
				// Remembered only if the file could be read: a read error may be gone by the next start
				if (mtime != 0 && std::ifstream(p).is_open()) {
					failureEntries.push_back(SongCache::Failure{mtime, folderMtime, fmt::format("line {}: {}", e.line(), e.what())}.toJson(p));
				}
			} catch (std::exception const& e) {
				// One song must not end the scan of the whole folder
				SpdLogger::error(LogSystem::SONGS, "Error loading song={}. Exception={}", p, e.what());
			}
		}
	} catch (std::exception const& e) {
		SpdLogger::error(LogSystem::SONGS, "Error accessing {}. Exception={}", parent, e.what());
	}
}

/// Store currently selected song on construction and restore the selection on destruction
/// Assumes that m_filtered has been modified and finds the old selection by pointer value.
/// Sets up math_cover so that the old selection is restored if possible, otherwise the first song is selected.
class Songs::RestoreSel {
	Songs& m_s;
	std::weak_ptr<Song> m_sel;
  public:
	/// constructor
	RestoreSel(Songs& s): m_s(s), m_sel(s.currentPtr()) {}
	~RestoreSel() {
		std::ptrdiff_t pos = 0;
		if (auto song = m_sel.lock()) {
			SongCollection& f = m_s.m_filtered;
			auto it = std::find(f.begin(), f.end(), song);
			if (it != f.end()) pos = it - f.begin();
		}
		m_s.math_cover.setTarget(pos, static_cast<std::ptrdiff_t>(m_s.size()));
	}
};

void Songs::update() {
	if (m_dirty && m_updateTimer.get() > 0.5) filter_internal(); // Update with newly loaded songs
	// A hack to move to the first song when the song screen is entered the first time
	static bool first = true;
	if (first) { first = false; math_cover.reset(); math_cover.setTarget(0, static_cast<std::ptrdiff_t>(size())); }
}

void Songs::setFilter(std::string const& val) {
	if (m_filter == val) return;
	m_filter = val;
	filter_internal();
}

void Songs::setFilter(SongFilterPtr filter) {
	if(m_songFilter == filter)
		return;

	m_songFilter = filter;

	filter_internal();
}

void Songs::filter_internal() {
	m_updateTimer.setValue(0.0);
	m_dirty = false;
	RestoreSel restore(*this);
	try {
		auto filtered = SongCollection();
		// if filter text is blank and no type filter is set, just display all songs.
		if (m_filter == std::string() && m_type == FilterType::None) {
			std::shared_lock<std::shared_mutex> l(m_mutex);
			filtered = m_songs;
		}
		else {
			auto filter = icu::UnicodeString::fromUTF8(
				UnicodeUtil::convertToUTF8(m_filter)
			);
			icu::ErrorCode icuError;

			std::shared_lock<std::shared_mutex> l(m_mutex);
			std::copy_if (m_songs.begin(), m_songs.end(), std::back_inserter(filtered), [&](std::shared_ptr<Song> it){
			// Filter by type first.
				if (m_type == FilterType::HasDance && !(*it).hasDance()) return false;
				if (m_type == FilterType::HasVocals && !(*it).hasVocals()) return false;
				if (m_type == FilterType::HasDuet && !(*it).hasDuet()) return false;
				if (m_type == FilterType::HasGuitar && !(*it).hasGuitars()) return false;
				if (m_type == FilterType::HasDrumsOrKeyboard && !(*it).hasDrums() && !(*it).hasKeyboard()) return false;
				if (m_type == FilterType::FullBand && (!(*it).hasVocals() || !(*it).hasGuitars() || (!(*it).hasDrums() && !(*it).hasKeyboard()))) return false;

		  // If search is not empty, filter by search term.
				if (!m_filter.empty()) {
					icu::StringSearch search = icu::StringSearch(filter, icu::UnicodeString::fromUTF8((*it).strFull()), UnicodeUtil::m_searchCollator.get(), nullptr, icuError);
					return (search.first(icuError) != USEARCH_DONE);
					}

		// If we still haven't returned, it must be a type match with an empty search string.
				return true;
			});
		}
		m_filtered.swap(filtered);
	} catch (...) {
		std::shared_lock<std::shared_mutex> l(m_mutex);
		SongCollection(m_songs.begin(), m_songs.end()).swap(m_filtered);  // Invalid regex => copy everything
	}
	sort_internal();
}

namespace {

	/// A functor that compares songs based on a selected member field of them.
	template<typename Field> class CmpByField {
		Field Song::* m_field;
		bool m_ascending;
	  public:
		/** @param field a pointer to the field to use (pointer to member) **/
		CmpByField(Field Song::* field, bool ascending): m_field(field), m_ascending(ascending) {}
		/// Compare left < right
		bool operator()(Song const& left , Song const& right) {
			return left.*m_field < right.*m_field;
		}
		/// Compare *left < *right
		bool operator()(std::shared_ptr<Song> const& left, std::shared_ptr<Song> const& right) {
			return operator()(*left, *right);
		}
	};

	template<> class CmpByField<std::string> {
		std::string Song::* m_field;
		bool m_ascending;
	  public:
		/** @param field a pointer to the field to use (pointer to member) **/
		CmpByField(std::string Song::* field, bool ascending): m_field(field), m_ascending(ascending) {}
		/// Compare left < right
		bool operator()(Song const& left , Song const& right) {
			icu::UnicodeString leftVal = icu::UnicodeString::fromUTF8(left.*m_field);
			icu::UnicodeString rightVal = icu::UnicodeString::fromUTF8(right.*m_field);
			icu::ErrorCode sortError;
			UCollationResult result = UnicodeUtil::m_sortCollator->compare(leftVal, rightVal, sortError);
			if (sortError.isSuccess()) {
				return result == UCOL_LESS ? m_ascending : !m_ascending;
			}
			else {
				throw std::runtime_error("unicode/error: Sorting comparison error in CmpByField<std::string> ");
			}
		}
		/// Compare *left < *right
		bool operator()(std::shared_ptr<Song> const& left, std::shared_ptr<Song> const& right) {
			return operator()(*left, *right);
		}
	};

	/// A helper for easily constructing CmpByField objects
	template <typename T> CmpByField<T> customComparator(T Song::*field, bool ascending) { return CmpByField<T>(field, ascending); }

	static const unsigned short types = 7;
}

std::string Songs::typeDesc() const {
	return toString(m_type);
}

void Songs::typeChange(SortChange diff) {
	if (diff == SortChange::RESET)
		m_type = FilterType::None;
	else {
		auto const currentType = toInt(m_type);
		int dir = to_underlying(diff);
		m_type = toFilterType((currentType + dir) % types);
		if (toInt(m_type) >= types)
			m_type = toFilterType(currentType + types);
	}
	filter_internal();
}

void Songs::typeCycle(unsigned short cat) {
	static const unsigned short categories[types] = { 0, 1, 2, 2, 3, 3, 4 };
	// Find the next matching category
	unsigned short type = 0;
	auto const currentType = static_cast<unsigned short>(m_type);
	for (auto t = static_cast<unsigned short>(categories[currentType] == cat ? currentType + 1 : 0); t < types; ++t) {
		if (categories[t] == cat) { 
			type = t;
			break;
		}
	}
	m_type = static_cast<FilterType>(type);
	filter_internal();
}

std::string Songs::getSortDescription() const {
	if(m_order < m_songOrders.size())
		return m_songOrders[m_order]->getDescription();

	throw std::logic_error("Internal error: unknown sort order in Songs::getSortDescription");
}

void Songs::sortChange(Game& game, SortChange diff) {
	switch(diff) {
		case SortChange::BACK:
			m_order.backward();
		break;
		case SortChange::FORWARD:
			m_order.forward();
		break;
		case SortChange::RESET:
			m_order.set(0u);
		break;
	}

	RestoreSel restore(*this);
	config["songs/sort-order"].ui() = m_order;

	sort_internal();
	writeConfig(game, false);
}

void Songs::sortSpecificChange(unsigned short sortOrder, bool descending) {
	if(sortOrder < m_songOrders.size())
		m_order = sortOrder;
	else
		m_order = 0;

	RestoreSel restore(*this);
	config["songs/sort-order"].ui() = m_order;
	sort_internal(descending);
}

void Songs::sort_internal(bool descending) {
	if(m_order >= m_songOrders.size()) {
		throw std::logic_error("Internal error: unknown sort order in Songs::sortChange");
	}

	auto& order = *m_songOrders[m_order];

	order.prepare(m_filtered, m_database);

	std::stable_sort(m_filtered.begin(), m_filtered.end(),
		[&](SongPtr const& a, SongPtr const& b) { return order(*a, *b); });

	if (descending) {
		std::reverse(m_filtered.begin(), m_filtered.end());
	}
}

std::shared_ptr<Song> Songs::currentPtr() const try {
	return m_filtered.at(static_cast<size_t>(math_cover.getTarget()));
} catch (std::out_of_range const&) { return nullptr; }

Song& Songs::current() try {
	return *m_filtered.at(static_cast<size_t>(math_cover.getTarget()));
} catch (std::out_of_range const& e) { throw std::runtime_error(std::string("songs/error: out-of-bounds access attempt for Songs: ") + e.what()); }

Song const& Songs::current() const try {
	return *m_filtered.at(static_cast<size_t>(math_cover.getTarget()));
} catch (std::out_of_range const& e) { throw std::runtime_error(std::string("songs/error: out-of-bounds access attempt for Songs: ") + e.what()); }

namespace {
	/// folder: where the song list goes; the link is made in its covers folder, and named in the list relative to it
	void dumpCover(xmlpp::Element* song, Song const& s, size_t num, fs::path const& folder) {
		try {
			if (exists(s.cover) && !isAudioFile(s.cover)) {  // A picture inside an audio file can't be linked to
				std::string const coverlink = fmt::format("covers/{:04d}{}", num, s.cover.extension().string());
				fs::path const link = folder / coverlink;
				if (fs::is_symlink(link)) fs::remove(link);
				create_symlink(s.cover, link);
				xmlpp::set_first_child_text(xmlpp::add_child_element(song, "cover"), coverlink);
			}
		} catch (std::exception& e) {
			SpdLogger::error(LogSystem::SONGS, "Error setting cover image for song={}({}). Exception={}", s.str(), s.path, e.what());
		}
	}

	template<typename SongCollection>
	void dumpXML(SongCollection const& svec, std::string const& filename) {
		xmlpp::Document doc;
		xmlpp::Element* songlist = doc.create_root_node("songlist");
		songlist->set_attribute("size", std::to_string(svec.size()));
		for (size_t i = 0; i < svec.size(); ++i) {
			Song const& s = *svec[i];
			xmlpp::Element* song = xmlpp::add_child_element(songlist, "song");
			song->set_attribute("num", std::to_string(i + 1));
			xmlpp::Element* collate = xmlpp::add_child_element(song, "collate");
			xmlpp::set_first_child_text(xmlpp::add_child_element(collate, "artist"), s.collateByArtist);
			xmlpp::set_first_child_text(xmlpp::add_child_element(collate, "title"), s.collateByTitle);
			xmlpp::set_first_child_text(xmlpp::add_child_element(song, "artist"), s.artist);
			xmlpp::set_first_child_text(xmlpp::add_child_element(song, "title"), s.title);
			if (!s.cover.empty()) dumpCover(song, s, i + 1, fs::path(filename).parent_path());
		}
		doc.write_to_file_formatted(filename, "UTF-8");
	}
}

void Songs::dumpSongs_internal(nlohmann::json const& cacheEntries) const {
	if (m_songlist.empty()) return;
	// Copies of the songs, read back from their cache entries: the main thread may be changing the songs themselves
	SongCollection svec;
	for (auto const& entry: cacheEntries) svec.push_back(std::make_shared<Song>(entry));
	std::sort(svec.begin(), svec.end(), customComparator(&Song::collateByArtist, true));
	fs::path coverpath = fs::path(m_songlist) / "covers";
	fs::create_directories(coverpath);
	dumpXML(svec, m_songlist + "/songlist.xml");
}

void Songs::addSongOrder(SongOrderPtr order) {
	m_songOrders.emplace_back(order);
}

void Songs::setToTarget(int target) {
	std::ptrdiff_t size = static_cast<int>(m_filtered.size());
	std::ptrdiff_t _current_target = static_cast<int>(target);
	if (size == 0) return;  // Do nothing if no songs are available
	_current_target = _current_target % size; // Ensure we do not go out of bounds
	if (_current_target < 0) {
		_current_target = size + _current_target;
	}
	math_cover.setTarget(_current_target, size);
}

void Songs::advance(int diff) {
	std::ptrdiff_t size = static_cast<int>(m_filtered.size());
	if (size == 0) return;  // Do nothing if no songs are available
	std::ptrdiff_t _current = (math_cover.getTarget() + diff) % size;
	if (_current < 0) _current += size;
	math_cover.setTarget(_current, size);
}
