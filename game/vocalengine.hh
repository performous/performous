#pragma once

#include "color.hh"
#include "notes.hh"

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

/// Gameplay rules and scoring of a vocal track, without audio, microphones, threads or config.
/// Feed it what was sung during each time step; it scores the notes and keeps the sung pitch for drawing.
class VocalEngine {
  public:
	static constexpr double TIMESTEP = 0.01; ///< The duration of one time step in seconds

	/// What a microphone heard during a time step
	struct Sung {
		double freq; ///< Frequency (Hz)
		double db; ///< Stable level (dB)
	};
	/// Options read from the configuration
	struct Settings {
		double thresholdFull = 0.5; ///< Error (semitones) up to which a note scores fully, see thresholdForFullScore()
		double thresholdNonzero = 1.5; ///< Error (semitones) from which a note scores nothing, see thresholdForNonzeroScore()
	};
	/// The sung pitch of each time step, brought back to the original key of the song: frequency and level, NaN and -inf where nothing was sung
	using Pitch = std::vector<std::pair<double, double>>;

	/// Score `vocal` (its notes' power and stars are written), `frames` time steps long, with the player's color for stars
	VocalEngine(VocalTrack& vocal, Color color, std::size_t frames);

	/// Advance by one time step, with the tone sung during it (none if nothing was sung).
	/// Returns true when a lyrics line has just been rated (see prevLineScore()).
	bool update(std::optional<Sung> sung);

	// State
	Settings settings;
	VocalTrack const& vocal() const { return m_vocal; }
	Pitch const& pitch() const { return m_pitch; }
	std::size_t pos() const { return m_pos; } ///< Time steps done (the first unused spot in pitch())
	double score() const { return m_score; } ///< Score of the song so far, [0, 1]
	double prevLineScore() const { return m_prevLineScore; } ///< Score of the previous line, [0, 1], negative if none
	unsigned activityTimer() const { return m_activitytimer; } ///< 1000 when singing, then decreases each step

  private:
	/// Calculate how well the last lyrics row went; returns true if it was rated
	bool calcRowRank();

	VocalTrack& m_vocal;
	Color m_color;
	Pitch m_pitch;
	std::size_t m_pos = 0;
	double m_score = 0.0; ///< score for current song
	double m_noteScore = 0.0; ///< score for current note
	double m_lineScore = 0.0; ///< score for current line
	double m_maxLineScore = 0.0; ///< maximum score for the previous line
	double m_prevLineScore = -1.0; ///< score for the previous line (normalized [0,1])
	unsigned m_activitytimer = 0;
	Notes::const_iterator m_scoreIt;
};
