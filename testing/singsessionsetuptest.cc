#include "common.hh"

#include "game/notes.hh"
#include "game/singsessionsetup.hh"
#include "game/songparserutil.hh"

#include <cmath>
#include <optional>
#include <string>

using SingSessionSetup::Mode;

namespace {
	std::optional<std::string> const KEEP = std::nullopt;
	std::optional<std::string> const LEAD = TrackName::VOCAL_LEAD;
	std::optional<std::string> const P2 = SongParserUtil::DUET_P2;
	std::optional<std::string> const BOTH = SongParserUtil::DUET_BOTH;

	Note note(double begin, double end, Note::Type type = Note::Type::NORMAL) {
		Note n;
		n.begin = begin;
		n.end = end;
		n.type = type;
		return n;
	}

	Note sleep(double at) { return note(at, at, Note::Type::SLEEP); }

	/// A track whose lyrics lines span the given periods, with a sleep note after each line
	VocalTrack track(std::vector<std::pair<double, double>> const& lines) {
		VocalTrack vocal("test");
		for (auto const& [begin, end]: lines) {
			vocal.notes.push_back(note(begin, (begin + end) / 2.0));
			vocal.notes.push_back(note((begin + end) / 2.0, end));
			vocal.notes.push_back(sleep(end));
		}
		vocal.findLineBegins();
		return vocal;
	}
}

TEST(UnitTest_SingSessionSetup, defaultTracks_alternate_lead_and_second_singer_in_duet_mode) {
	EXPECT_THAT(SingSessionSetup::defaultTracks(4, 3, Mode::DUET), ElementsAre(LEAD, P2, LEAD, P2));
}

TEST(UnitTest_SingSessionSetup, defaultTracks_give_a_single_player_the_lead) {
	EXPECT_THAT(SingSessionSetup::defaultTracks(1, 2, Mode::DUET), ElementsAre(LEAD));
}

TEST(UnitTest_SingSessionSetup, defaultTracks_keep_the_selectors_of_a_single_track_song) {
	EXPECT_THAT(SingSessionSetup::defaultTracks(3, 1, Mode::DUET), ElementsAre(KEEP, KEEP, KEEP));
	EXPECT_THAT(SingSessionSetup::defaultTracks(2, 0, Mode::DUET), ElementsAre(KEEP, KEEP));
}

TEST(UnitTest_SingSessionSetup, defaultTracks_give_only_the_first_player_both_singers_in_normal_mode) {
	EXPECT_THAT(SingSessionSetup::defaultTracks(3, 3, Mode::NORMAL), ElementsAre(BOTH));
	EXPECT_THAT(SingSessionSetup::defaultTracks(2, 1, Mode::NORMAL), ElementsAre(BOTH));
}

TEST(UnitTest_SingSessionSetup, plan_gives_each_player_their_selection_in_duet_mode) {
	auto const session = SingSessionSetup::plan({1, 2, 1}, Mode::DUET, true);
	EXPECT_THAT(session.playerTracks, ElementsAre(1u, 2u, 1u));
	EXPECT_THAT(session.shownTracks, ElementsAre(1u, 2u));
	EXPECT_EQ(1u, session.selectedVocal);
	EXPECT_TRUE(session.singingDuet);
}

TEST(UnitTest_SingSessionSetup, plan_shows_the_tracks_in_player_order) {
	auto const session = SingSessionSetup::plan({2, 0, 2, 1}, Mode::DUET, true);
	EXPECT_THAT(session.shownTracks, ElementsAre(2u, 0u, 1u));
	EXPECT_EQ(2u, session.selectedVocal);
}

TEST(UnitTest_SingSessionSetup, plan_gives_everyone_the_first_selection_in_normal_mode) {
	auto const session = SingSessionSetup::plan({0, 2, 1}, Mode::NORMAL, true);
	EXPECT_THAT(session.playerTracks, ElementsAre(0u, 0u, 0u));
	EXPECT_THAT(session.shownTracks, ElementsAre(0u));
	EXPECT_EQ(0u, session.selectedVocal);
	EXPECT_FALSE(session.singingDuet);
}

TEST(UnitTest_SingSessionSetup, plan_is_no_duet_when_everyone_sings_the_same_track) {
	auto const session = SingSessionSetup::plan({1, 1}, Mode::DUET, true);
	EXPECT_THAT(session.shownTracks, ElementsAre(1u));
	EXPECT_FALSE(session.singingDuet);
}

TEST(UnitTest_SingSessionSetup, plan_is_no_duet_for_a_single_player) {
	auto const session = SingSessionSetup::plan({1}, Mode::DUET, true);
	EXPECT_THAT(session.playerTracks, ElementsAre(1u));
	EXPECT_FALSE(session.singingDuet);
}

TEST(UnitTest_SingSessionSetup, plan_is_no_duet_when_the_song_has_none) {
	EXPECT_FALSE(SingSessionSetup::plan({0, 1}, Mode::DUET, false).singingDuet);
}

TEST(UnitTest_SingSessionSetup, plan_needs_a_player) {
	EXPECT_THROW(SingSessionSetup::plan({}, Mode::DUET, true), std::logic_error);
}

TEST(UnitTest_VocalTrack, findLineBegins_starts_a_line_with_the_first_note_and_after_each_sleep) {
	VocalTrack vocal("test");
	vocal.notes = { note(1.0, 2.0), note(2.0, 3.0), sleep(3.0), note(10.0, 11.0), sleep(11.0), note(20.0, 21.0), note(22.0, 23.0) };
	vocal.findLineBegins();
	EXPECT_THAT(vocal.lineBegins, ElementsAre(1.0, 10.0, 20.0));
}

TEST(UnitTest_VocalTrack, findLineBegins_starts_no_line_after_a_final_sleep) {
	VocalTrack vocal("test");
	vocal.notes = { note(1.0, 2.0), sleep(2.0) };
	vocal.findLineBegins();
	EXPECT_THAT(vocal.lineBegins, ElementsAre(1.0));
}

TEST(UnitTest_VocalTrack, findLineBegins_finds_nothing_without_notes) {
	VocalTrack vocal("test");
	vocal.findLineBegins();
	EXPECT_THAT(vocal.lineBegins, IsEmpty());
}

TEST(UnitTest_VocalTrack, findLineBegins_forgets_the_previous_lines) {
	VocalTrack vocal = track({{1.0, 2.0}});
	vocal.notes = { note(5.0, 6.0) };
	vocal.findLineBegins();
	EXPECT_THAT(vocal.lineBegins, ElementsAre(5.0));
}

TEST(UnitTest_VocalTrack, reload_forgets_the_lines) {
	VocalTrack vocal = track({{1.0, 2.0}});
	vocal.reload();
	EXPECT_THAT(vocal.lineBegins, IsEmpty());
}

TEST(UnitTest_VocalTrack, nextLineBegin_is_the_first_line_beginning_at_from_or_later) {
	VocalTrack const vocal = track({{1.0, 2.0}, {10.0, 12.0}, {30.0, 31.0}});
	EXPECT_DOUBLE_EQ(1.0, vocal.nextLineBegin(0.0));
	EXPECT_DOUBLE_EQ(10.0, vocal.nextLineBegin(1.5));
	EXPECT_DOUBLE_EQ(10.0, vocal.nextLineBegin(10.0));
	EXPECT_DOUBLE_EQ(30.0, vocal.nextLineBegin(10.5));
	EXPECT_TRUE(std::isnan(vocal.nextLineBegin(30.5)));
}

TEST(UnitTest_SingSessionSetup, instrumentalBreakSkip_goes_to_three_seconds_before_the_next_line) {
	VocalTrack const vocal = track({{1.0, 2.0}, {30.0, 31.0}});
	std::vector<VocalTrack const*> const tracks{ &vocal };
	EXPECT_DOUBLE_EQ(30.0 - 3.0 - 5.0, SingSessionSetup::instrumentalBreakSkip(tracks, 5.0));
}

TEST(UnitTest_SingSessionSetup, instrumentalBreakSkip_ignores_the_lines_already_on_screen) {
	// Lines show 4 s ahead: at 7 s the line of 10 s is on screen, so the skip goes to the line after it
	VocalTrack const vocal = track({{10.0, 11.0}, {40.0, 41.0}});
	std::vector<VocalTrack const*> const tracks{ &vocal };
	EXPECT_DOUBLE_EQ(40.0 - 3.0 - 7.0, SingSessionSetup::instrumentalBreakSkip(tracks, 7.0));
	EXPECT_DOUBLE_EQ(10.0 - 3.0 - 5.0, SingSessionSetup::instrumentalBreakSkip(tracks, 5.0));
}

TEST(UnitTest_SingSessionSetup, instrumentalBreakSkip_stops_at_the_track_that_sings_again_first) {
	VocalTrack const first = track({{1.0, 2.0}, {50.0, 51.0}});
	VocalTrack const second = track({{1.5, 2.5}, {40.0, 41.0}});
	std::vector<VocalTrack const*> const tracks{ &first, &second };
	EXPECT_DOUBLE_EQ(40.0 - 3.0 - 5.0, SingSessionSetup::instrumentalBreakSkip(tracks, 5.0));
	std::vector<VocalTrack const*> const swapped{ &second, &first };
	EXPECT_DOUBLE_EQ(40.0 - 3.0 - 5.0, SingSessionSetup::instrumentalBreakSkip(swapped, 5.0));
}

TEST(UnitTest_SingSessionSetup, instrumentalBreakSkip_leaves_out_a_track_that_has_finished) {
	VocalTrack const finished = track({{1.0, 2.0}});
	VocalTrack const singing = track({{1.0, 2.0}, {40.0, 41.0}});
	std::vector<VocalTrack const*> const tracks{ &finished, &singing };
	EXPECT_DOUBLE_EQ(40.0 - 3.0 - 5.0, SingSessionSetup::instrumentalBreakSkip(tracks, 5.0));
}

TEST(UnitTest_SingSessionSetup, instrumentalBreakSkip_is_nan_when_no_track_sings_again) {
	VocalTrack const finished = track({{1.0, 2.0}});
	std::vector<VocalTrack const*> const tracks{ &finished };
	EXPECT_TRUE(std::isnan(SingSessionSetup::instrumentalBreakSkip(tracks, 5.0)));
	EXPECT_TRUE(std::isnan(SingSessionSetup::instrumentalBreakSkip({}, 5.0)));
}
