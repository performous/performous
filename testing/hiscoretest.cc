#include "common.hh"

#include "game/configuration.hh"
#include "game/hiscore.hh"
#include "game/libxml++.hh"

#include <stdexcept>
#include <string>
#include <vector>

namespace {
	constexpr SongId song = 1;
	constexpr SongId otherSong = 2;
	constexpr PlayerId alice = 10;
	constexpr PlayerId bob = 11;
	constexpr unsigned short easy = 0;
	constexpr unsigned short hard = 2;
	constexpr unsigned short defaultLimit = 16;  // game/highscore_maximum_stored_scores in schema.xml

	/// Hiscore reads game/highscore_minimum, game/highscore_maximum_stored_scores and game/difficulty from the global
	/// config, so each test sets its own
	struct UnitTest_Hiscore: public testing::Test {
		void SetUp() override {
			config.swap(m_savedConfig);
			setMinimum(2000);
			setLimit(defaultLimit);
			setDifficulty(easy);
		}
		void TearDown() override {
			config.swap(m_savedConfig);
		}

		static void setMinimum(unsigned short value) { config["game/highscore_minimum"] = ConfigItem(value); }
		static void setLimit(unsigned short value) { config["game/highscore_maximum_stored_scores"] = ConfigItem(value); }
		static void setDifficulty(unsigned short value) { config["game/difficulty"] = ConfigItem(value); }

		static std::vector<unsigned> scoresOf(Hiscore::HiscoreVector const& items) {
			std::vector<unsigned> scores;
			for (auto const& item: items) scores.push_back(item.score);
			return scores;
		}

		/// Loads the hiscore elements of an XML document, as Database::load() does
		static void load(Hiscore& hiscore, std::string const& elements) {
			xmlpp::DomParser parser;
			parser.parse_memory("<performous><hiscores>" + elements + "</hiscores></performous>");
			hiscore.load(parser.get_document()->get_root_node()->find("/performous/hiscores/hiscore"));
		}

	private:
		Config m_savedConfig;
	};
}

// reachedHiscore

TEST_F(UnitTest_Hiscore, FirstScoreOfASongIsAHiscore) {
	Hiscore hiscore;
	EXPECT_TRUE(hiscore.reachedHiscore(5000, song, easy, "vocals"));
}

TEST_F(UnitTest_Hiscore, ScoreBelowTheMinimumIsNoHiscore) {
	Hiscore hiscore;
	EXPECT_FALSE(hiscore.reachedHiscore(1999, song, easy, "vocals"));
	EXPECT_TRUE(hiscore.reachedHiscore(2000, song, easy, "vocals"));
}

TEST_F(UnitTest_Hiscore, ScoreAboveTheMaximumThrows) {
	Hiscore hiscore;
	EXPECT_NO_THROW(hiscore.reachedHiscore(Hiscore::MaximumScorePoints, song, easy, "vocals"));
	EXPECT_THROW(hiscore.reachedHiscore(Hiscore::MaximumScorePoints + 1, song, easy, "vocals"), std::logic_error);
}

TEST_F(UnitTest_Hiscore, FullListOnlyTakesABetterScore) {
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i)
		hiscore.addHiscore(5000, alice, song, easy, "vocals");
	ASSERT_EQ(hiscore.size(), defaultLimit);

	EXPECT_FALSE(hiscore.reachedHiscore(4000, song, easy, "vocals"));
	EXPECT_FALSE(hiscore.reachedHiscore(5000, song, easy, "vocals"));  // A tie does not push anyone out
	EXPECT_TRUE(hiscore.reachedHiscore(5001, song, easy, "vocals"));
}

TEST_F(UnitTest_Hiscore, ListIsNotFullBelowTheMaximumCount) {
	Hiscore hiscore;
	for (unsigned i = 0; i + 1 < defaultLimit; ++i)
		hiscore.addHiscore(5000, alice, song, easy, "vocals");
	EXPECT_TRUE(hiscore.reachedHiscore(2000, song, easy, "vocals"));
}

TEST_F(UnitTest_Hiscore, EachSongTrackAndLevelHasItsOwnList) {
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i)
		hiscore.addHiscore(9000, alice, song, easy, "vocals");

	EXPECT_FALSE(hiscore.reachedHiscore(3000, song, easy, "vocals"));
	EXPECT_TRUE(hiscore.reachedHiscore(3000, otherSong, easy, "vocals"));
	EXPECT_TRUE(hiscore.reachedHiscore(3000, song, hard, "vocals"));
	EXPECT_TRUE(hiscore.reachedHiscore(3000, song, easy, "guitar"));
}

TEST_F(UnitTest_Hiscore, LimitComesFromTheConfig) {
	setLimit(2);
	Hiscore hiscore;
	hiscore.addHiscore(5000, alice, song, easy, "vocals");
	EXPECT_TRUE(hiscore.reachedHiscore(4000, song, easy, "vocals"));
	hiscore.addHiscore(5000, alice, song, easy, "vocals");
	EXPECT_FALSE(hiscore.reachedHiscore(4000, song, easy, "vocals"));
	EXPECT_TRUE(hiscore.reachedHiscore(5001, song, easy, "vocals"));
}

TEST_F(UnitTest_Hiscore, LimitOfZeroKeepsEveryScoreAboveTheMinimum) {
	setLimit(0);
	Hiscore hiscore;
	for (unsigned i = 0; i < 3u * defaultLimit; ++i)
		hiscore.addHiscore(9000, alice, song, easy, "vocals");
	hiscore.addHiscore(2000, bob, song, easy, "vocals");
	hiscore.addHiscore(1999, bob, song, easy, "vocals");
	EXPECT_EQ(hiscore.size(), 3u * defaultLimit + 1);
}

TEST_F(UnitTest_Hiscore, LoweringTheLimitRemovesNoScore) {
	Hiscore hiscore;
	for (unsigned i = 0; i < 4; ++i)
		hiscore.addHiscore(5000 + i, alice, song, easy, "vocals");
	setLimit(2);
	EXPECT_EQ(hiscore.size(), 4u);
	EXPECT_EQ(hiscore.queryHiscore(std::nullopt, song, "vocals").size(), 4u);
	EXPECT_FALSE(hiscore.reachedHiscore(5000, song, easy, "vocals"));  // Below the top 2
	EXPECT_TRUE(hiscore.reachedHiscore(5003, song, easy, "vocals"));  // Beats the second best
}

// celebration

TEST_F(UnitTest_Hiscore, LowScoreInAnEmptyListIsNotCelebrated) {
	Hiscore hiscore;
	EXPECT_EQ(hiscore.celebration(2000, song, easy, "vocals"), 0.0f);
	EXPECT_EQ(hiscore.celebration(3000, song, easy, "vocals"), 0.0f);
}

TEST_F(UnitTest_Hiscore, GreatScoreInAnEmptyListIsCelebratedModestly) {
	Hiscore hiscore;
	EXPECT_NEAR(hiscore.celebration(7000, song, easy, "vocals"), 1.0f / 6.0f, 1e-5f);
	EXPECT_NEAR(hiscore.celebration(8000, song, easy, "vocals"), 0.2f, 1e-5f);
}

TEST_F(UnitTest_Hiscore, PointsAboveTheFullScoreAddNoCelebration) {
	Hiscore hiscore;
	EXPECT_EQ(hiscore.celebration(Hiscore::MaximumScorePoints, song, easy, "vocals"), hiscore.celebration(8000, song, easy, "vocals"));
}

TEST_F(UnitTest_Hiscore, TopScoreInAFullListIsCelebratedMost) {
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i)
		hiscore.addHiscore(3000 + 100 * i, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.celebration(3000, song, easy, "vocals"), 0.0f);  // Not in the list
	EXPECT_NEAR(hiscore.celebration(5000, song, easy, "vocals"), 0.9f, 1e-5f);
	EXPECT_NEAR(hiscore.celebration(8000, song, easy, "vocals"), 1.0f, 1e-5f);
}

TEST_F(UnitTest_Hiscore, LastPlaceInAFullListIsCelebratedALittle) {
	Hiscore hiscore;
	hiscore.addHiscore(3900, alice, song, easy, "vocals");
	for (unsigned i = 0; i + 1 < defaultLimit; ++i)
		hiscore.addHiscore(6000, alice, song, easy, "vocals");
	EXPECT_NEAR(hiscore.celebration(4000, song, easy, "vocals"), 0.35f / 3.0f, 1e-5f);
}

TEST_F(UnitTest_Hiscore, CelebrationGrowsWithTheScoresBeaten) {
	Hiscore hiscore;
	float previous = hiscore.celebration(7000, song, easy, "vocals");
	for (unsigned i = 0; i < defaultLimit; ++i) {
		hiscore.addHiscore(5000, alice, song, easy, "vocals");
		float const current = hiscore.celebration(7000, song, easy, "vocals");
		EXPECT_GT(current, previous);
		previous = current;
	}
}

TEST_F(UnitTest_Hiscore, CelebrationOnlyCountsScoresOfTheSameList) {
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i) {
		hiscore.addHiscore(5000, alice, otherSong, easy, "vocals");
		hiscore.addHiscore(5000, alice, song, hard, "vocals");
		hiscore.addHiscore(5000, alice, song, easy, "guitar");
	}
	EXPECT_NEAR(hiscore.celebration(7000, song, easy, "vocals"), 1.0f / 6.0f, 1e-5f);
}

TEST_F(UnitTest_Hiscore, CelebrationFollowsASmallerLimit) {
	setLimit(4);
	Hiscore hiscore;
	for (unsigned i = 0; i < 4; ++i)
		hiscore.addHiscore(5000, alice, song, easy, "vocals");
	EXPECT_NEAR(hiscore.celebration(8000, song, easy, "vocals"), 1.0f, 1e-5f);
}

TEST_F(UnitTest_Hiscore, CelebrationWithoutALimitComparesWithTheBestScores) {
	setLimit(0);
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i)
		hiscore.addHiscore(7500, alice, song, easy, "vocals");
	for (unsigned i = 0; i < defaultLimit; ++i)
		hiscore.addHiscore(3000, alice, song, easy, "vocals");
	EXPECT_NEAR(hiscore.celebration(7000, song, easy, "vocals"), 1.0f / 6.0f, 1e-5f);  // Beats only scores outside the best 16
	EXPECT_NEAR(hiscore.celebration(8000, song, easy, "vocals"), 1.0f, 1e-5f);
}

TEST_F(UnitTest_Hiscore, CelebrationWorksWithTheHighestMinimum) {
	setMinimum(8000);
	Hiscore hiscore;
	EXPECT_EQ(hiscore.celebration(7999, song, easy, "vocals"), 0.0f);
	EXPECT_NEAR(hiscore.celebration(8000, song, easy, "vocals"), 0.2f, 1e-5f);
}

// stars

TEST_F(UnitTest_Hiscore, StarsNeedMoreThanHalfOfTheScores) {
	Hiscore hiscore;
	for (unsigned i = 0; i < 8; ++i) hiscore.addHiscore(5000 + 100 * i, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.stars(9000, song, easy, "vocals"), Hiscore::Stars::NONE);
	EXPECT_EQ(hiscore.stars(5650, song, easy, "vocals"), Hiscore::Stars::NONE);
	hiscore.addHiscore(4000, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.stars(9000, song, easy, "vocals"), Hiscore::Stars::GOLD);
	EXPECT_EQ(hiscore.stars(5650, song, easy, "vocals"), Hiscore::Stars::SILVER);
}

TEST_F(UnitTest_Hiscore, FirstPlaceIsGoldAndTheNextThreeAreSilver) {
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i) hiscore.addHiscore(5000 + 100 * i, alice, song, easy, "vocals");  // Up to 6500
	EXPECT_EQ(hiscore.stars(6501, song, easy, "vocals"), Hiscore::Stars::GOLD);
	EXPECT_EQ(hiscore.stars(6500, song, easy, "vocals"), Hiscore::Stars::SILVER);  // As good as the top score is not gold
	EXPECT_EQ(hiscore.stars(6450, song, easy, "vocals"), Hiscore::Stars::SILVER);  // 2nd
	EXPECT_EQ(hiscore.stars(6301, song, easy, "vocals"), Hiscore::Stars::SILVER);  // 4th
	EXPECT_EQ(hiscore.stars(6300, song, easy, "vocals"), Hiscore::Stars::SILVER);  // 4th, as the equal one is 3rd
	EXPECT_EQ(hiscore.stars(6200, song, easy, "vocals"), Hiscore::Stars::NONE);  // 5th, after the equal one
	EXPECT_EQ(hiscore.stars(6150, song, easy, "vocals"), Hiscore::Stars::NONE);
	EXPECT_EQ(hiscore.stars(4000, song, easy, "vocals"), Hiscore::Stars::NONE);  // Not in the list
}

TEST_F(UnitTest_Hiscore, AsGoodAsTheTopScoreIsSilverHoweverManyShareIt) {
	Hiscore hiscore;
	for (unsigned i = 0; i < 10; ++i) hiscore.addHiscore(6000, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.stars(6001, song, easy, "vocals"), Hiscore::Stars::GOLD);
	EXPECT_EQ(hiscore.stars(6000, song, easy, "vocals"), Hiscore::Stars::SILVER);
	EXPECT_EQ(hiscore.stars(5999, song, easy, "vocals"), Hiscore::Stars::NONE);
}

TEST_F(UnitTest_Hiscore, StarsOnlyCountScoresOfTheSameList) {
	Hiscore hiscore;
	for (unsigned i = 0; i < 9; ++i) hiscore.addHiscore(5000, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.stars(6000, song, easy, "vocals"), Hiscore::Stars::GOLD);
	EXPECT_EQ(hiscore.stars(6000, otherSong, easy, "vocals"), Hiscore::Stars::NONE);
	EXPECT_EQ(hiscore.stars(6000, song, hard, "vocals"), Hiscore::Stars::NONE);
	EXPECT_EQ(hiscore.stars(6000, song, easy, "guitar"), Hiscore::Stars::NONE);
}

TEST_F(UnitTest_Hiscore, StarsFollowTheNumberOfScoresThatAreShown) {
	setLimit(8);
	Hiscore hiscore;
	for (unsigned i = 0; i < 4; ++i) hiscore.addHiscore(5000 + 100 * i, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.stars(9000, song, easy, "vocals"), Hiscore::Stars::NONE);
	hiscore.addHiscore(5400, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.stars(9000, song, easy, "vocals"), Hiscore::Stars::GOLD);
	EXPECT_EQ(hiscore.stars(5350, song, easy, "vocals"), Hiscore::Stars::SILVER);  // 2nd
	EXPECT_EQ(hiscore.stars(5250, song, easy, "vocals"), Hiscore::Stars::NONE);  // 3rd
	for (unsigned short limit: {0, 256}) {  // No limit, or more than are shown: 16 are a full list
		setLimit(limit);
		Hiscore many;
		for (unsigned i = 0; i < 8; ++i) many.addHiscore(5000 + 100 * i, alice, song, easy, "vocals");
		EXPECT_EQ(many.stars(9000, song, easy, "vocals"), Hiscore::Stars::NONE);
		for (unsigned i = 0; i < 40; ++i) many.addHiscore(4000, alice, song, easy, "vocals");
		EXPECT_EQ(many.stars(9000, song, easy, "vocals"), Hiscore::Stars::GOLD);
		EXPECT_EQ(many.stars(5450, song, easy, "vocals"), Hiscore::Stars::SILVER);  // 4th
		EXPECT_EQ(many.stars(5350, song, easy, "vocals"), Hiscore::Stars::NONE);  // 5th
	}
}

// addHiscore

TEST_F(UnitTest_Hiscore, AddRequiresATrack) {
	Hiscore hiscore;
	EXPECT_THROW(hiscore.addHiscore(5000, alice, song, easy, ""), std::runtime_error);
	EXPECT_EQ(hiscore.size(), 0u);
}

TEST_F(UnitTest_Hiscore, AddIgnoresAScoreBelowTheMinimum) {
	Hiscore hiscore;
	hiscore.addHiscore(1000, alice, song, easy, "vocals");
	EXPECT_EQ(hiscore.size(), 0u);
	EXPECT_FALSE(hiscore.hasHiscore(song));
}

TEST_F(UnitTest_Hiscore, AddIgnoresAScoreThatDoesNotMakeAFullList) {
	Hiscore hiscore;
	for (unsigned i = 0; i < defaultLimit; ++i)
		hiscore.addHiscore(5000, alice, song, easy, "vocals");
	hiscore.addHiscore(4000, bob, song, easy, "vocals");
	EXPECT_EQ(hiscore.size(), defaultLimit);
}

// Queries

TEST_F(UnitTest_Hiscore, BestScoreComesFirst) {
	Hiscore hiscore;
	hiscore.addHiscore(3000, alice, song, easy, "vocals");
	hiscore.addHiscore(9000, bob, song, easy, "vocals");
	hiscore.addHiscore(6000, alice, song, easy, "vocals");

	EXPECT_EQ(hiscore.getHiscore(song), 9000u);
	EXPECT_THAT(scoresOf(hiscore.getHiscores(song)), ElementsAre(9000u, 6000u, 3000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "vocals")), ElementsAre(9000u, 6000u, 3000u));
}

TEST_F(UnitTest_Hiscore, EarlierScoreStaysAheadOfAnEqualOne) {
	Hiscore hiscore;
	hiscore.addHiscore(5000, alice, song, easy, "vocals");
	hiscore.addHiscore(5000, bob, song, easy, "vocals");
	auto const scores = hiscore.getHiscores(song);
	ASSERT_EQ(scores.size(), 2u);
	EXPECT_EQ(scores[0].playerid, alice);
	EXPECT_EQ(scores[1].playerid, bob);
}

TEST_F(UnitTest_Hiscore, SongWithoutScoreHasNone) {
	Hiscore hiscore;
	hiscore.addHiscore(5000, alice, song, easy, "vocals");
	EXPECT_FALSE(hiscore.hasHiscore(otherSong));
	EXPECT_EQ(hiscore.getHiscore(otherSong), 0u);
	EXPECT_THAT(hiscore.getHiscores(otherSong), IsEmpty());
}

TEST_F(UnitTest_Hiscore, QueriesOnlySeeTheCurrentDifficulty) {
	Hiscore hiscore;
	hiscore.addHiscore(4000, alice, song, easy, "vocals");
	hiscore.addHiscore(8000, bob, song, hard, "vocals");

	setDifficulty(easy);
	EXPECT_EQ(hiscore.getHiscore(song), 4000u);
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "")), ElementsAre(4000u));

	setDifficulty(hard);
	EXPECT_EQ(hiscore.getHiscore(song), 8000u);
	EXPECT_THAT(scoresOf(hiscore.getHiscores(song)), ElementsAre(8000u));

	setDifficulty(1);
	EXPECT_FALSE(hiscore.hasHiscore(song));
}

TEST_F(UnitTest_Hiscore, QueryFiltersByPlayerSongAndTrack) {
	Hiscore hiscore;
	hiscore.addHiscore(7000, alice, song, easy, "vocals");
	hiscore.addHiscore(6000, bob, song, easy, "vocals");
	hiscore.addHiscore(5000, alice, song, easy, "guitar");
	hiscore.addHiscore(4000, alice, otherSong, easy, "vocals");

	EXPECT_THAT(scoresOf(hiscore.queryHiscore(alice, std::nullopt, "")), ElementsAre(7000u, 5000u, 4000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(alice, song, "")), ElementsAre(7000u, 5000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "vocals")), ElementsAre(7000u, 6000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, std::nullopt, "guitar")), ElementsAre(5000u));
}

TEST_F(UnitTest_Hiscore, QueryReturnsAtMostMaxScores) {
	Hiscore hiscore;
	hiscore.addHiscore(9000, alice, song, easy, "vocals");
	hiscore.addHiscore(8000, alice, song, easy, "vocals");
	hiscore.addHiscore(7000, alice, song, easy, "vocals");

	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "", 1u)), ElementsAre(9000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "", 2u)), ElementsAre(9000u, 8000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "", 5u)), ElementsAre(9000u, 8000u, 7000u));
}

// Loading and saving

TEST_F(UnitTest_Hiscore, LoadsAllAttributes) {
	Hiscore hiscore;
	load(hiscore, R"(<hiscore playerid="10" songid="1" track="guitar" level="2" unixtime="1700000000">7500</hiscore>)");
	setDifficulty(hard);
	auto const scores = hiscore.getHiscores(song);
	ASSERT_EQ(scores.size(), 1u);
	EXPECT_EQ(scores[0].score, 7500u);
	EXPECT_EQ(scores[0].playerid, alice);
	EXPECT_EQ(scores[0].track, "guitar");
	EXPECT_EQ(scores[0].level, hard);
	EXPECT_EQ(scores[0].unixtime.count(), 1700000000);
}

TEST_F(UnitTest_Hiscore, LoadDefaultsToVocalsOnTheFirstLevel) {
	Hiscore hiscore;
	load(hiscore, R"(<hiscore playerid="10" songid="1">7500</hiscore>)");
	auto const scores = hiscore.getHiscores(song);
	ASSERT_EQ(scores.size(), 1u);
	EXPECT_EQ(scores[0].track, "vocals");
	EXPECT_EQ(scores[0].level, 0u);
	EXPECT_EQ(scores[0].unixtime.count(), 0);
}

TEST_F(UnitTest_Hiscore, LoadRefusesAnIncompleteEntry) {
	Hiscore hiscore;
	EXPECT_THROW(load(hiscore, R"(<hiscore songid="1">7500</hiscore>)"), std::runtime_error);
	EXPECT_THROW(load(hiscore, R"(<hiscore playerid="10">7500</hiscore>)"), std::runtime_error);
	EXPECT_THROW(load(hiscore, R"(<hiscore playerid="10" songid="1"/>)"), std::runtime_error);
	EXPECT_EQ(hiscore.size(), 0u);
}

TEST_F(UnitTest_Hiscore, SavedScoresLoadBackTheSame) {
	Hiscore saved;
	saved.addHiscore({9000, alice, song, easy, "vocals", std::chrono::seconds(1600000000)});
	saved.addHiscore({6000, bob, song, hard, "guitar", std::chrono::seconds(1700000000)});

	xmlpp::Document doc;
	auto* root = doc.create_root_node("hiscores");
	saved.save(root);
	Hiscore loaded;
	loaded.load(root->find("hiscore"));

	ASSERT_EQ(loaded.size(), 2u);
	auto const easyScores = loaded.queryHiscore(std::nullopt, song, "");
	ASSERT_EQ(easyScores.size(), 1u);
	EXPECT_EQ(easyScores[0].score, 9000u);
	EXPECT_EQ(easyScores[0].playerid, alice);
	EXPECT_EQ(easyScores[0].track, "vocals");
	EXPECT_EQ(easyScores[0].unixtime.count(), 1600000000);
	setDifficulty(hard);
	auto const hardScores = loaded.queryHiscore(std::nullopt, song, "");
	ASSERT_EQ(hardScores.size(), 1u);
	EXPECT_EQ(hardScores[0].score, 6000u);
	EXPECT_EQ(hardScores[0].playerid, bob);
	EXPECT_EQ(hardScores[0].track, "guitar");
	EXPECT_EQ(hardScores[0].unixtime.count(), 1700000000);
}

TEST_F(UnitTest_Hiscore, LoadKeepsScoresBelowARaisedMinimum) {
	// A score saved when the minimum was lower must survive raising the minimum, or the next save drops it for good
	Hiscore hiscore;
	setMinimum(6000);
	load(hiscore, R"(<hiscore playerid="10" songid="1">4000</hiscore>)");
	EXPECT_EQ(hiscore.size(), 1u);
}

TEST_F(UnitTest_Hiscore, LoadRefusesAScoreAboveTheMaximum) {
	Hiscore hiscore;
	EXPECT_THROW(load(hiscore, R"(<hiscore playerid="10" songid="1">10001</hiscore>)"), std::runtime_error);
	EXPECT_EQ(hiscore.size(), 0u);
}

TEST_F(UnitTest_Hiscore, MoveScoresGivesTheScoresOfOneSongToAnother) {
	Hiscore hiscore;
	hiscore.addHiscore(9000, alice, otherSong, easy, "vocals");
	hiscore.addHiscore(7000, bob, otherSong, easy, "vocals");
	hiscore.addHiscore(8000, bob, song, easy, "vocals");
	constexpr SongId thirdSong = 3;
	hiscore.addHiscore(6000, alice, thirdSong, easy, "vocals");
	hiscore.moveScores(otherSong, song);
	EXPECT_FALSE(hiscore.hasHiscore(otherSong));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, song, "")), ElementsAre(9000u, 8000u, 7000u));
	EXPECT_THAT(scoresOf(hiscore.queryHiscore(std::nullopt, thirdSong, "")), ElementsAre(6000u));
	EXPECT_EQ(hiscore.size(), 4u);
}
