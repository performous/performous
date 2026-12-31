#pragma once
#include "color.hh"
#include "fs.hh"
#include "notes.hh"
#include "animvalue.hh"
#include "tonesource.hh"
#include "vocalengine.hh"
#include "vocalrecorder.hh"

#include <nlohmann/json_fwd.hpp>

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <utility>

class Song;

/// A singer: a voice (a microphone in the game), and the scoring of its vocal track.
/// The singing engine thread calls prepare() and update() while the drawing reads the rest.
struct Player {
	/// what the player sings
	std::unique_ptr<ToneSource> m_tones;
	/// player color for bars, waves, scores
	Color m_color;
	/// scoring of the vocal track
	VocalEngine m_engine;
	/// constructor
	Player(VocalTrack& vocal, std::unique_ptr<ToneSource> tones);

	std::string const& getId() const;

	/// prepares the tone source
	void prepare();
	/// updates player stats
	void update(VocalEngine::Settings const& settings);
	/// fader for text feedback display: 1 when a lyrics line has just been rated, then down to 0. Only for the drawing thread.
	double feedback() const;
	/// what the player sang so far and the track, for a game report (see VocalRecorder)
	nlohmann::json report() const;
	/// Steps of VocalEngine::activityTimer() over which activity() fades from 1 to 0 once the singer stops
	static constexpr double ACTIVITY_FADE_STEPS = 300.0;
	/// player activity singing: 1 or more while singing, then down to 0 over the last ACTIVITY_FADE_STEPS steps
	float activity() const { return static_cast<float>(m_engine.activityTimer() / ACTIVITY_FADE_STEPS); }
	/// get player's score
	unsigned getScore() const {
		return static_cast<unsigned>(10000.0 * m_engine.score());
	}
	/**Operator for sorting by score.*/
	bool operator < (Player const& other) const
	{
		return other.m_engine.score() < m_engine.score();
	}

  private:
	VocalRecorder m_recorder; ///< what happened, for bug reports
	std::atomic<unsigned> m_ratedLines{0}; ///< lyrics lines rated so far, written by the engine thread
	mutable unsigned m_shownLines = 0; ///< m_ratedLines when feedback() last started the fader
	mutable AnimValue m_feedbackFader{0.0, 2.0};
};

using PlayerId = unsigned;

/** Static Information of a player, not
  dependent from current song.

  Used for Players Management.
  */
struct PlayerItem {
	PlayerItem() = default;
	PlayerItem(const PlayerId& _id) : id{_id} {}

	PlayerId id; ///< unique identifier for this PlayerItem, Link to hiscore

	std::string name; ///< name displayed and used for searching the player
	fs::path picture; ///< the filename which was passed from xml (and is written back)
	fs::path path; ///< a full path to a picture shown, generated from picture above
/* Future ideas
	std::string displayedName; /// artist name, short name, nick (can be changed)
	std::map<std::string, int> scores; /// map between a Song and the highest score the Player achieved
*/

	/**For insertion in set.
	 Provides ordering and ensures id is unique.*/
	bool operator< (PlayerItem const& pi) const
	{
		return id < pi.id;
	}

	/**Checks if a player has the same name.
	  Used to find a PlayerItem with the same name.*/
	bool operator== (PlayerItem const& pi) const
	{
		return name == pi.name;
	}
};
