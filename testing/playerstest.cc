#include "common.hh"

#include "game/players.hh"

TEST(Players, AddsSecondPlayerWhenOnlyIdZeroExists) {
	// assign_id_internal() used to return 0 again when the highest existing id was 0, so the add failed
	Players players;
	players.addPlayer("Alice", "", 0);
	players.addPlayer("Bob");
	players.update();
	EXPECT_EQ(players.count(), 2u);
	ASSERT_TRUE(players.lookup("Bob").has_value());
	EXPECT_EQ(players.lookup("Bob").value(), 1u);
}

TEST(Players, TrimsNames) {
	Players players;
	players.addPlayer(" Bob ");
	players.update();
	EXPECT_TRUE(players.lookup("Bob").has_value());
	EXPECT_FALSE(players.lookup(" Bob ").has_value());
}

TEST(Players, RefusesEmptyAndBlankNames) {
	Players players;
	players.addPlayer("");
	players.addPlayer("   ");
	players.update();
	EXPECT_EQ(players.count(), 0u);
}

TEST(Players, DisambiguatesNamesThatCollideAfterTrimming) {
	Players players;
	players.addPlayer("Bob", "", 3);
	players.addPlayer("Bob ", "", 7);
	players.update();
	EXPECT_EQ(players.count(), 2u);
	EXPECT_EQ(players.lookup(PlayerId{3}), std::optional<std::string>("Bob"));
	EXPECT_EQ(players.lookup(PlayerId{7}), std::optional<std::string>("Bob (2)"));
}

TEST(Players, CurrentIdIsTheSelectedPlayersId) {
	Players players;
	EXPECT_FALSE(players.currentId().has_value());
	players.addPlayer("Carol", "", 5);
	players.update();
	ASSERT_TRUE(players.currentId().has_value());
	EXPECT_EQ(players.currentId().value(), 5u);
}
