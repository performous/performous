#pragma once

#include "vocalengine.hh"

#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <mutex>
#include <optional>
#include <vector>

/// Records what a singer sang during a song so that it can be saved as a bug report and replayed through the
/// gameplay rules, as GameRecorder does for the instruments.
///
/// The recording is a flat list, in order. Every sung or silent entry covers one or more time steps of VocalEngine:
/// - ["t", full, nonzero]: the scoring thresholds in use from now on (see VocalEngine::Settings)
/// - ["n", freq, freq, ...]: time steps with a tone, and its frequency at each one (Hz)
/// - ["q", count]: time steps without any tone
/// - ["s", score, line]: the score and the score of the previous line after the last step, if they changed.
///   They are looked at every STATE_STEPS steps and when a line is rated.
///
/// It contains no audio, no lyrics, no names and no paths.
/// The singing engine thread records; any thread may read the entries.
class VocalRecorder {
  public:
	static constexpr std::size_t STATE_STEPS = 10;

	VocalRecorder();
	/// Record the time step that `engine` has just done with `sung`; `rated` is what its update() returned
	void step(VocalEngine const& engine, std::optional<VocalEngine::Sung> const& sung, bool rated);
	nlohmann::json entries() const;

  private:
	struct Entry {
		char type;
		double a; ///< Full threshold, frequency, number of steps or score
		double b; ///< Nonzero threshold or score of the previous line
	};
	mutable std::mutex m_mutex; ///< Protects m_entries
	std::vector<Entry> m_entries;
	std::optional<VocalEngine::Settings> m_settings;
	double m_score = 0.0, m_prevLineScore = -1.0;
};

/// What the scoring reads from a vocal track: its notes ([begin, end, note, previous note, type] each, type as in Note::Type),
/// the score factor and the end time
nlohmann::json vocalTrackToJson(VocalTrack const& track);
