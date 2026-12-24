#pragma once

#include "song.hh"
#include "xml.hh"

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>
#include <string>
#include <stdexcept>
#include <optional>

/**Exception which will be thrown when loading or
  saving Players fails.*/
struct SongItemsException: public std::runtime_error {
	SongItemsException (std::string const& msg) :
		runtime_error(msg)
	{}
};

using SongId = unsigned;

struct SongItem
{
	SongId id = 0; ///< The unique id for every song

	/** This data is stored separate because it is read in before
	  the song is added.
	  The artist and title as the song file gives them. A database saved by
	  an older version holds their sorting form instead ("Beatles,The"),
	  until the song is found again.
	  */
	std::string artist;
	std::string title;

	std::shared_ptr<Song> getSong() const;
	void setSong(std::shared_ptr<Song>);

	bool isBroken() const;
	void setBroken(bool broken = true);

	bool operator< (SongItem const& other) const
	{
		return id < other.id;
	}

private:
	bool m_broken = false;
	std::shared_ptr<Song> m_song;
};

/**A list of songs for the database.

  Every song has a unique id managed by that database.
  This class was introduced to hide the implementation
  detail which data structure is used for the list away.

  The items are kept in a std::set ordered by id. Two indexes beside it
  find an item by artist and title, and by song, without going through
  every item: libraries of 25000 songs and more took seconds to load and
  to sort by score. Each index answers exactly what a search through the
  items in id order would. */
class SongItems {
public:
	SongItems() = default;
	SongItems(SongItems const& other): m_songs(other.items()) { reindex(); }
	SongItems& operator=(SongItems const& other) {
		if (this != &other) {
			auto songs = other.items();
			std::lock_guard<std::recursive_mutex> l(m_mutex);
			m_songs = std::move(songs);
			reindex();
		}
		return *this;
	}

	void load(xml::ElementSet const& nodes);
	void save(tinyxml2::XMLElement& songs);

	/**Adds a song item.
	  If the id does not exist or is not unique, a new one will be assigned.
	  There will be no check if artist and title already exist - if you
	  need that you want addSong().
	 */
	SongId addSongItem(std::string const& artist, std::string const& title, bool broken = false, std::optional<SongId> id = std::nullopt);
	/**Adds or Links an already existing song with an songitem.

	  The id will be assigned and artist and title will be filled in.
	  If there is already a song with the same artist and title the existing
	  will be used.

	  Afterwards the pointer to the song will be stored for entire available
	  song information.

	  lookup is used internally to achieve that.
	  */
	void addSong(std::shared_ptr<Song> song);

	/**Lookup a songid for a specific song.
	  @return a value only if a song was found.*/
	std::optional<SongId> lookup(std::shared_ptr<Song> song) const { if (song) return lookup(*song); return std::nullopt; };
	std::optional<SongId> lookup(Song const& song) const;

	SongId getSongId(SongPtr const&) const;
	SongPtr getSong(SongId) const;

	/**Lookup the artist + title for a specific song.
	  @return "Unknown Song" if nothing is found.
	  */
	std::optional<std::string> lookup (const SongId& id) const;

	std::size_t size() const { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_songs.size(); }

	/**Removes the duplicate items that #992 left in databases saved by older versions.

	  Each start sorted the saved sorting form again ("A Team,The" became "Team,The,A"),
	  so the song got a new item and its hiscores stayed on the old ids.
	  Items whose names end up the same when sorted until they no longer change are one song.
	  The kept item is the one the song can still be found by.
	  @return for each removed id, the id that was kept, to move the hiscores to.
	  */
	std::map<SongId, SongId> mergeDuplicates();

private:
	SongId assign_id_internal() const;
	/// The lowest id of the items with this artist and title, ignoring case
	std::optional<SongId> findByName(std::string const& artist, std::string const& title) const;

	using songs_t = std::set<SongItem>;
	songs_t items() const { std::lock_guard<std::recursive_mutex> l(m_mutex); return m_songs; }
	songs_t::const_iterator find(SongId id) const;

	/// Every change to m_songs goes through these, to keep the indexes in step
	void index(SongItem const& item);
	void unindex(SongItem const& item);
	void reindex();

	/// The song loader thread adds songs (addSong) while the main thread looks them up, e.g. to sort by score.
	/// Every public method takes this lock; recursive, as addSong() goes through the public lookup() and addSongItem().
	mutable std::recursive_mutex m_mutex;
	songs_t m_songs;
	/// Ids by case-folded artist and title as the items hold them: the original name, or the sorting form of an older database
	std::map<std::pair<std::string, std::string>, std::set<SongId>> m_byName;
	/// Ids by the song an item holds; items without a song are not in it
	std::unordered_map<Song const*, std::set<SongId>> m_bySong;
};
