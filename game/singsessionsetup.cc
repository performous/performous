#include "singsessionsetup.hh"

#include "notes.hh"
#include "songparserutil.hh"
#include "util.hh"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace SingSessionSetup {
	std::vector<std::optional<std::string>> defaultTracks(std::size_t players, std::size_t tracks, Mode mode) {
		// Normal mode: the selectors of the other players are not used, only the first one is shown
		if (mode == Mode::NORMAL) return { SongParserUtil::DUET_BOTH };
		std::vector<std::optional<std::string>> result(players);
		if (tracks > 1) {
			for (std::size_t player = 0; player < players; ++player) {
				result[player] = (player % 2 ? SongParserUtil::DUET_P2 : TrackName::VOCAL_LEAD);
			}
		}
		return result;
	}

	Session plan(std::vector<unsigned> const& selections, Mode mode, bool songHasDuet) {
		if (selections.empty()) throw std::logic_error("SingSessionSetup::plan needs at least one player");
		Session session;
		for (std::size_t player = 0; player < selections.size(); ++player) {
			unsigned track = selections[mode == Mode::DUET ? player : 0];
			session.playerTracks.push_back(track);
			if (std::find(session.shownTracks.begin(), session.shownTracks.end(), track) == session.shownTracks.end()) {
				session.shownTracks.push_back(track);
			}
		}
		session.selectedVocal = selections.front();
		bool const sameVoice = std::all_of(selections.begin(), selections.end(), [&](unsigned track) { return track == selections.front(); });
		session.singingDuet = songHasDuet && mode == Mode::DUET && selections.size() > 1 && !sameVoice;
		return session;
	}

	double instrumentalBreakSkip(std::vector<VocalTrack const*> const& tracks, double time) {
		double skip = getNaN();
		for (VocalTrack const* track: tracks) {
			double const next = track->nextLineBegin(time + 4.0);
			if (std::isnan(next)) continue;  // This track has nothing left to sing
			double const d = next - 3.0 - time;
			if (!(d > skip)) skip = d;  // Keep the smallest (notice NaN handling)
		}
		return skip;
	}
}
