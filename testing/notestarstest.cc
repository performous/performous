#include "common.hh"

#include "game/notes.hh"

#include <atomic>
#include <thread>
#include <vector>

// Stars of a note: added by the singing engine thread while the note graph draws them

namespace {
	/// A color telling which star it is, with every component set so that a half-written color shows
	Color starColor(std::size_t i) {
		float v = static_cast<float>(i + 1);
		return Color(v, v, v, v);
	}
}

TEST(NoteStars, KeepTheColorsInTheOrderTheyWereAdded) {
	NoteStars stars;
	EXPECT_TRUE(stars.empty());
	EXPECT_TRUE(stars.add(starColor(0)));
	EXPECT_TRUE(stars.add(starColor(1)));
	ASSERT_EQ(stars.size(), 2u);
	EXPECT_EQ(stars[0], starColor(0));
	EXPECT_EQ(stars[1], starColor(1));
	EXPECT_THAT(std::vector<Color>(stars.begin(), stars.end()), ElementsAre(starColor(0), starColor(1)));
}

TEST(NoteStars, IgnoreStarsPastTheCapacity) {
	NoteStars stars;
	for (std::size_t i = 0; i < NoteStars::CAPACITY; ++i) EXPECT_TRUE(stars.add(starColor(i)));
	EXPECT_FALSE(stars.add(starColor(NoteStars::CAPACITY)));
	EXPECT_EQ(stars.size(), NoteStars::CAPACITY);
	EXPECT_EQ(stars[NoteStars::CAPACITY - 1], starColor(NoteStars::CAPACITY - 1));
}

TEST(NoteStars, ClearRemovesThemAll) {
	NoteStars stars;
	stars.add(starColor(0));
	stars.clear();
	EXPECT_TRUE(stars.empty());
	EXPECT_EQ(stars.begin(), stars.end());
}

TEST(NoteStars, ACopiedNoteKeepsItsStars) {
	Note note;
	note.stars.add(starColor(0));
	Note copy = note;
	note.stars.add(starColor(1));
	ASSERT_EQ(copy.stars.size(), 1u);
	EXPECT_EQ(copy.stars[0], starColor(0));
	copy = note;
	EXPECT_EQ(copy.stars.size(), 2u);
}

// Run under ThreadSanitizer to check for data races; without it, it still checks that a star is never seen half written.
TEST(NoteStars, CanBeDrawnWhileTheEngineAddsThem) {
	std::vector<Note> notes(2000);
	std::atomic<bool> done{false};
	std::thread engine([&] {
		for (std::size_t player = 0; player < NoteStars::CAPACITY; ++player)
			for (auto const& note: notes) note.stars.add(starColor(player));
		done = true;
	});
	bool allComplete = true;
	while (!done) {
		for (auto const& note: notes) {
			std::size_t i = 0;
			for (Color const& star: note.stars) {
				allComplete &= star == starColor(i++);
			}
		}
	}
	engine.join();
	EXPECT_TRUE(allComplete);
	for (auto const& note: notes) EXPECT_EQ(note.stars.size(), NoteStars::CAPACITY);
}
