#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

class VocalTrack;

/// Who sings which vocal track, as chosen in the voices menu before a song starts, and where Start skips a break to.
/// Plain logic without screens or audio, kept out of ScreenSing so that it can be tested.
namespace SingSessionSetup {
	/// Entries of the "Duet mode / Normal mode" selector, in menu order
	enum class Mode : unsigned { DUET = 0, NORMAL = 1 };

	/// The track each vocal track selector starts on when the voices menu opens, as a name for Song::getVocalTrack().
	/// There is one entry for each player that gets a selector: in normal mode only the first player gets one, and they
	/// sing both parts. With several tracks in duet mode, every other player takes the second singer's part.
	/// nullopt leaves the selector where it is (a song with a single vocal track).
	std::vector<std::optional<std::string>> defaultTracks(std::size_t players, std::size_t tracks, Mode mode);

	/// The vocal tracks of a session, as indexes in the song's vocal tracks
	struct Session {
		std::vector<unsigned> playerTracks; ///< the track sung by each player
		std::vector<unsigned> shownTracks; ///< the tracks to lay out, top to bottom: in player order, without duplicates
		unsigned selectedVocal = 0; ///< the track of the first player
		bool singingDuet = false; ///< the players sing different parts of a duet
	};

	/// The session that the selectors of the voices menu make.
	/// selections holds the track picked in each player's selector (one per player, at least one).
	/// In normal mode every player sings the first player's track.
	Session plan(std::vector<unsigned> const& selections, Mode mode, bool songHasDuet);

	/// How far ahead the Start button skips an instrumental break at time: to 3 s before the next line of the track that
	/// sings again first. The next line of a track is its first line not on screen yet (LayoutSinger shows lines 4 s ahead).
	/// NaN when no track sings again.
	double instrumentalBreakSkip(std::vector<VocalTrack const*> const& tracks, double time);
}
