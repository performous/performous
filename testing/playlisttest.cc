#include "common.hh"

#include "game/playlist.hh"

#include <atomic>
#include <thread>

namespace {
	void fill(PlayList& list, unsigned count) {  // PlayList holds a mutex, so it can't be returned by value
		for (unsigned i = 0; i < count; ++i) list.addSong(std::make_shared<Song>());
	}
}

TEST(PlayList, OutOfRangeIndicesAreIgnored) {
	// Indices come from web clients (/api/remove, /api/move): they used to erase/rotate out of bounds.
	PlayList list;
	fill(list, 2);
	EXPECT_FALSE(list.removeSong(4000000000u));
	EXPECT_FALSE(list.removeSong(2));
	list.swap(0, 7);
	list.move(9, 0);
	list.move(0, 9);
	EXPECT_EQ(list.getSong(2), nullptr);
	EXPECT_EQ(list.getList().size(), 2u);
}

TEST(PlayList, ValidIndicesStillWork) {
	PlayList list;
	fill(list, 3);
	auto first = list.getList()[0];
	auto last = list.getList()[2];
	list.swap(0, 2);
	EXPECT_EQ(list.getList()[0], last);
	EXPECT_EQ(list.getList()[2], first);
	EXPECT_TRUE(list.removeSong(1));
	EXPECT_EQ(list.getList().size(), 2u);
	EXPECT_EQ(list.getSong(0), last);
	EXPECT_EQ(list.getList().size(), 1u);
}

TEST(PlayList, ReadingTheListWhileTheWebServerChangesItIsSafe) {
	// The screens draw the list while the web server adds and removes songs from its own thread.
	// getList() used to return the list itself, so a reader could walk freed memory.
	PlayList list;
	fill(list, 2);
	std::atomic<bool> done{false};
	std::thread web([&] {
		for (unsigned i = 0; i < 20000; ++i) {
			list.addSong(std::make_shared<Song>());
			list.addSong(std::make_shared<Song>());
			list.removeSong(0);
			list.removeSong(0);
		}
		done = true;
	});
	while (!done) {
		for (auto const& song: list.getList()) ASSERT_NE(song, nullptr);
		EXPECT_FALSE(list.isEmpty());
	}
	web.join();
	EXPECT_EQ(list.size(), 2u);
}

TEST(PlayList, ActionsOnAShownSongFollowThatSong) {
	// The playlist screen shows song #2 and the player picks "Remove". Meanwhile a phone removed song #1:
	// removing index 1 would now take song #3, so the screen names the song it showed.
	PlayList list;
	fill(list, 3);
	auto const songs = list.getList();
	EXPECT_TRUE(list.removeSong(0));
	EXPECT_TRUE(list.removeSong(1, songs[1]));
	ASSERT_EQ(list.size(), 1u);
	EXPECT_EQ(list.getList()[0], songs[2]);
	// The song is gone, so nothing else is removed in its place
	EXPECT_FALSE(list.removeSong(0, songs[1]));
	EXPECT_EQ(list.getSong(0, songs[1]), nullptr);
	EXPECT_FALSE(list.moveBy(0, songs[1], 1));
	EXPECT_EQ(list.size(), 1u);
}

TEST(PlayList, ActionsFindTheShownSongWhereItMoved) {
	PlayList list;
	fill(list, 3);
	auto const songs = list.getList();
	list.move(0, 2);  // A phone moves song #1 to the end: the shown song #2 is now first
	EXPECT_EQ(list.getSong(1, songs[1]), songs[1]);
	EXPECT_EQ(list.getList(), (PlayList::SongList{songs[2], songs[0]}));
}

TEST(PlayList, MovingAShownSongSwapsItWithItsNeighbour) {
	PlayList list;
	fill(list, 3);
	auto const songs = list.getList();
	list.removeSong(0);  // Shown as #3, songs[2] is now #2
	EXPECT_TRUE(list.moveBy(2, songs[2], -1));  // "Move up"
	EXPECT_EQ(list.getList(), (PlayList::SongList{songs[2], songs[1]}));
	EXPECT_FALSE(list.moveBy(0, songs[2], -1));  // Already first
	EXPECT_EQ(list.getList(), (PlayList::SongList{songs[2], songs[1]}));
}

TEST(PlayList, GetNextOnAnEmptyListGivesNoSong) {
	// A phone can empty the list between the screen's isEmpty() and getNext()
	PlayList list;
	EXPECT_EQ(list.getNext(), nullptr);
	fill(list, 1);
	EXPECT_NE(list.getNext(), nullptr);
	EXPECT_TRUE(list.isEmpty());
}
