#pragma once

#include "animvalue.hh"
#include "notes.hh"
#include "playevent.hh"
#include "util.hh"

#include <cmath>
#include <optional>
#include <utility>
#include <vector>

struct DanceNote {
	DanceNote(Note const& note) :
		note(note), hitAnim(0.0, 5.0), releaseTime(), error(getNaN()), score(0), isHit(false) {}
	Note note;
	AnimValue hitAnim; /// for animating hits (graphics only)
	std::optional<double> releaseTime; /// tells when a hold was ended
	double error; /// time difference between hit and correct time (negative = late)
	int score;
	bool isHit;
};

typedef std::vector<DanceNote> DanceNotes;

/// Gameplay rules and scoring of dance tracks, without graphics, audio or config.
/// Feed it the song time and the panel presses; it reports what happened through a Listener.
class DanceEngine {
  public:
	static constexpr double maxTolerance = 0.15; // Maximum error in seconds
	/// Points of a hit, from its error from a perfect hit (in seconds)
	static double points(double error);
	/// Accuracy [0, 1] of a hit, from its error (in seconds)
	static double accuracy(double error) { return 1.0 - (std::abs(error) / maxTolerance); }

	/// Notifications of what happened, for popups and for hiding idle players
	struct Listener {
		virtual ~Listener() = default;
		virtual void onStop() {} ///< The song entered a stop
		virtual void onBigStreak(int /*streak*/) {}
		virtual void onNotePassed(double /*time*/) {} ///< A note left the timing window, hit or not
	};
	/// Options read from the configuration
	struct Settings {
		bool missPenalty = false; ///< game/instrument_miss_penalty
	};
	using Stops = std::vector<std::pair<double, double>>; ///< Song::Stops: time and duration, in chart time

	DanceEngine(Listener& listener, Stops const& stops);

	/// Select the notes to play (a track and difficulty)
	void setNotes(Notes const& notes);
	/// Reset what InstrumentGraph::unjoin() resets
	void resetScore();

	// Call these once per frame, in this order: beginFrame, input for each panel press or release, update
	/// Start a frame at a song time: apply the stops and score the notes that have left their window.
	/// Returns the chart time that the other calls take (the song stands still in stops).
	double beginFrame(double songTime);
	void input(double time, unsigned panel, bool pressed);
	void update(double time);

	// State
	Settings settings;
	DanceNotes& notes() { return m_notes; } ///< Mutable for the hit animations
	DanceNotes const& notes() const { return m_notes; }
	double getNotesBeginTime() const { return m_notes.empty() ? getInf() : m_notes.front().note.begin; }
	bool pressed(unsigned panel) const { return m_pressed[panel]; }
	double score() const { return m_score; }
	double scoreFactor() const { return m_scoreFactor; }
	int streak() const { return m_streak; }
	int longestStreak() const { return m_longestStreak; }

  private:
	/// Score the notes that have left their timing window
	void passNotes(double time);

	Listener& m_listener;
	Stops const& m_stops;
	DanceNotes m_notes; /// contains the dancing notes for current game mode and difficulty
	DanceNotes::iterator m_notesIt; /// the first note that hasn't gone away yet
	DanceNotes::iterator m_activeNotes[max_panels]; /// hold notes that are currently pressed down
	bool m_pressed[max_panels]; /// is certain panel pressed currently
	bool m_insideStop = false;
	double m_score = 0.0; /// unnormalized scores
	double m_scoreFactor = 1.0; /// normalization factor
	int m_streak = 0; /// player's current streak/combo
	int m_longestStreak = 0; /// player's longest streak/combo
	int m_bigStreak = 0; /// next limit when a popup appears
};
