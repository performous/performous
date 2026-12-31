#pragma once

#include "hiscoreitem.hh"
#include "libxml++.hh"
#include "player.hh"
#include "songitems.hh"

#include <set>
#include <string>
#include <vector>

class Hiscore {
public:
	static const unsigned MaximumScorePoints;

	void load(xmlpp::NodeSet const& n);
	void save(xmlpp::Element *players);

	/**Check if you reached a new highscore.

	  Each song, track and level keeps at most config:"game/highscore_maximum_stored_scores" scores (0 means no limit).
	  Once that list is full, only a score better than one in it is a hiscore. Lowering the setting
	  removes no saved score: it only makes the list full sooner.

	  @param score is a value between 0 and 10000. values below config:"game/highscore_minimum" will lead to instant disqualification.
	  @return true if the score make it into the list
	  @return false if addNewHiscore does not make sense for that score.
	  */
	bool reachedHiscore(unsigned score, SongId songid, unsigned short level, std::string const& track) const;

	/**How big a celebration (e.g. confetti) a new score deserves. Call this before the score is added.

	  A good score counts a little, and beating the scores already in the list counts most. A low score
	  in an empty list therefore gets nothing, and a new top score in a full list gets nearly everything.

	  @param score is a value between 0 and 10000, as for reachedHiscore().
	  @return 0 for no celebration (always so if the score does not make it into the list), up to 1 for the biggest.
	  */
	float celebration(unsigned score, SongId songid, unsigned short level, std::string const& track) const;

	enum class Stars { NONE, SILVER, GOLD };

	/**Which stars a new score earns. Call this before the score is added.

	  There are only stars when the list already has more than half of the scores that it shows (with 16: at least 9),
	  because the top of a short list is easy to reach. A new top score is gold. The rest of the first quarter of the
	  list (with 16: places 2 to 4) is silver, and so is a score as good as the top score. A score as good as any other
	  comes after it.
	  */
	Stars stars(unsigned score, SongId songid, unsigned short level, std::string const& track) const;

	/**Add a specific highscore into the list.

	  @pre Hiscore is added.

	  There is no check regarding if it is useful to add this hiscore.
	  To check this, use reachedHiscore() first.

	  The method will check if all ids are non-negative and the score
	  in its valid interval. If one of this conditions is not net a
	  HiscoreException will be raised.
	  */
	void addHiscore(unsigned score, const PlayerId& playerid, SongId songid, unsigned short level, std::string const& track);
	void addHiscore(HiscoreItem&&);

	using HiscoreVector = std::vector<HiscoreItem>;

	/// This queries the database for a sorted vector of highscores. The defaults mean to query everything.
	/// @param max limits the number of elements returned.
	unsigned getHiscore(unsigned songid) const;
	std::vector<HiscoreItem> getHiscores(unsigned songid) const;
	HiscoreVector queryHiscore(std::optional<PlayerId> playerid, std::optional<SongId> songid, std::string const& track, std::optional<unsigned> max = std::nullopt) const;
	bool hasHiscore(const SongId& songid) const;
	/// Gives the scores of one song to another, when the database finds that both ids are the same song
	void moveScores(SongId from, SongId to);
	std::size_t size() const { return m_hiscore.size(); }

  private:
	using hiscore_t = std::multiset<HiscoreItem>;
	hiscore_t m_hiscore;
	unsigned short currentLevel() const;
};
