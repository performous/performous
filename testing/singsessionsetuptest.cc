#include "common.hh"

#include "game/singsessionsetup.hh"
#include "game/songparserutil.hh"

#include <optional>
#include <string>

using SingSessionSetup::Mode;

namespace {
	std::optional<std::string> const KEEP = std::nullopt;
	std::optional<std::string> const LEAD = TrackName::VOCAL_LEAD;
	std::optional<std::string> const P2 = SongParserUtil::DUET_P2;
	std::optional<std::string> const BOTH = SongParserUtil::DUET_BOTH;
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
