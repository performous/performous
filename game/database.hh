#pragma once

#include "color.hh"
#include "controllers.hh"
#include "fs.hh"
#include "hiscore.hh"
#include "players.hh"
#include "scoreitem.hh"
#include "songitems.hh"
#include <optional>
#include <string>
#include <ostream>

/**Access to a database for performous which holds
  Player-, Hiscore-, Song-, Track- and (in future)
  Partydata.

  This is a facade for Players, Hiscore and SongItems.

  Will be initialized at the very beginning of
  the program.

  The current lists (Players and scores) are used
  to pass the information which players have won
  to the ScoreScreen and then to the players window.
 */
class Database {
public:
	/**Will try to load the database.
	  If it does not succeed the error will be ignored.
	  Only some information will be printed on stderr.
	  */
	Database(fs::path const& filename);
	/**Will try to save the database.
	  This will even be done if the loading failed.
	  It tries to create the directory above the file.
	  */
	~Database();

	/**Loads the whole database from xml.
	  A bad player, song or hiscore entry (e.g. no id, or a score too high) is left out and logged,
	  and the others are still loaded. If any entry is left out, or the file cannot be read at all,
	  a copy of the file is kept as database.xml.bad (or .bad.1, .bad.2, ... if older copies exist),
	  because save() writes only what was loaded.
	  @post filled database
	  */
	void load();
	/**Saves the whole database to xml.
	  Will write out everything to the file given in the constructor, @see file()
	*/
	void save();

	friend class ScreenHiscore;
	friend class ScreenPlayers;
	friend class ScreenSing;
	friend class ScoreWindow;
	friend class LayoutSinger;
	friend class NoteGraph;
	friend class Engine;
	friend struct DatabaseTestAccess; ///< The unit tests set the current scores
private: // will be bypassed by above friend declaration
	typedef std::list<Player> cur_players_t;
	typedef std::list<ScoreItem> cur_scores_t;
	typedef std::map<std::string, PlayerId> players_devices_t;

	//This fields are misused as additional parameters
	cur_players_t cur;
	cur_scores_t scores;

	/// Remembers which player was last selected for a given score source device, see rememberedPlayerForDevice().
	players_devices_t playersByDevices;
public: // methods for database management

	/**A facade for Players::addPlayer.*/
	void addPlayer(std::string const& name, std::string const& picture = "", std::optional<PlayerId> id = std::nullopt);
	Players const& getPlayers() const;
	/**A facade for SongItems::addSong.*/
	void addSong(std::shared_ptr<Song> s);
	/**A facade for Hiscore::addHiscore.
	 The ids will be looked up first by using the songs and current players data.
	 */
	void addHiscore(std::shared_ptr<Song> s);

	/**Looks up which player was last selected for the given score source device (e.g. a microphone id),
	  so that a returning player can be pre-selected instead of searched for by name each time.
	 */
	std::optional<PlayerId> rememberedPlayerForDevice(std::string const& deviceId) const;

public: // methods for database queries
	/**A facade for Hiscore::reachedHiscore.
	  Queries if the current player with current score has reached a new hiscore
	  for the song s.
	 */
	bool reachedHiscore(std::shared_ptr<Song> s) const;

	/**A facade for Hiscore::celebration.
	  How big a celebration (0 to 1) this new score of the song s deserves.
	 */
	float celebration(std::shared_ptr<Song> s, ScoreItem const& score) const;

	/**A facade for Hiscore::stars.
	  Which stars this new score of the song s earns.
	 */
	Hiscore::Stars stars(std::shared_ptr<Song> s, ScoreItem const& score) const;

	std::vector<HiscoreItem> queryPerSongHiscore(std::shared_ptr<Song> s, std::string const& track = {}) const;

	bool hasHiscore(Song const& s) const;
	unsigned getHiscore(Song const& s) const;
	unsigned getHiscore(SongPtr const& s) const;
	std::vector<HiscoreItem> getHiscores(SongPtr const& s) const;
	bool noPlayers() const;

private:
	fs::path m_filename;

	Players m_players;
	Hiscore m_hiscores;
	SongItems m_songs;
};
