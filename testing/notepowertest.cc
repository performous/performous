#include "common.hh"

#include "game/notes.hh"

#include <atomic>
#include <thread>
#include <vector>

// Power (glow) of a note: written by the singing engine thread while the note graph draws it

TEST(NotePower, KeepsTheValueWritten) {
	Note note;
	note.power = 0.5f;
	EXPECT_EQ(note.power.get(), 0.5f);
	note.power = note.power * 0.5f;
	EXPECT_EQ(note.power, 0.25f);
}

TEST(NotePower, ACopiedNoteKeepsItsPower) {
	Note note;
	note.power = 0.75f;
	Note copy = note;
	note.power = 0.0f;
	EXPECT_EQ(copy.power, 0.75f);
	copy = note;
	EXPECT_EQ(copy.power, 0.0f);
}

// Run under ThreadSanitizer to check for data races
TEST(NotePower, CanBeDrawnWhileTheEngineWritesIt) {
	std::vector<Note> notes(2000);
	for (auto& note: notes) note.power = 0.0f; // A new note has no power yet (NaN)
	std::atomic<bool> done{false};
	std::thread engine([&] {
		for (int step = 1; step <= 16; ++step)
			for (auto const& note: notes) note.power = static_cast<float>(step);
		done = true;
	});
	bool allWhole = true;
	while (!done) {
		for (auto const& note: notes) {
			float power = note.power;
			allWhole &= power >= 0.0f && power <= 16.0f && power == static_cast<float>(static_cast<int>(power));
		}
	}
	engine.join();
	EXPECT_TRUE(allWhole);
	for (auto const& note: notes) EXPECT_EQ(note.power, 16.0f);
}
