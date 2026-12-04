#include "common.hh"

#include "game/danceengine.hh"

#include <initializer_list>
#include <vector>

// DanceEngine driven by panel presses at known song times, without graphics, audio or config.

namespace {
	struct Step { unsigned panel; double begin, end; Note::Type type; };

	Notes makeNotes(std::initializer_list<Step> steps) {
		Notes out;
		for (auto const& s: steps) {
			Note n;
			n.begin = s.begin;
			n.end = s.end;
			n.note = static_cast<float>(s.panel);
			n.type = s.type;
			out.push_back(n);
		}
		return out;
	}

	Step tap(unsigned panel, double t) { return {panel, t, t, Note::Type::TAP}; }
	Step hold(unsigned panel, double begin, double end) { return {panel, begin, end, Note::Type::HOLDBEGIN}; }
	Step mine(unsigned panel, double t) { return {panel, t, t, Note::Type::MINE}; }

	struct Recorder: DanceEngine::Listener {
		unsigned stops = 0, passed = 0;
		std::vector<int> bigStreaks;
		void onStop() override { ++stops; }
		void onBigStreak(int streak) override { bigStreaks.push_back(streak); }
		void onNotePassed(double) override { ++passed; }
	};

	/// Plays the role of DanceGraph::engine()
	struct Player {
		Recorder listener;
		DanceEngine::Stops stops;
		DanceEngine engine;
		explicit Player(Notes const& notes, DanceEngine::Stops s = {}): stops(std::move(s)), engine(listener, stops) {
			engine.settings.missPenalty = true;
			engine.setNotes(notes);
		}
		/// Run one frame at song time t with the given presses (true) and releases (false); returns the chart time
		double frame(double t, std::initializer_list<std::pair<unsigned, bool>> events = {}) {
			double time = engine.beginFrame(t);
			for (auto const& [panel, pressed]: events) engine.input(time, panel, pressed);
			engine.update(time);
			return time;
		}
		/// Press and release a panel
		void step(double t, unsigned panel) { frame(t, {{panel, true}}); frame(t + 0.01, {{panel, false}}); }
	};
}

TEST(DanceEngine, PointsDependOnTheTimingError) {
	EXPECT_EQ(DanceEngine::points(0.0), 50.0);
	EXPECT_EQ(DanceEngine::points(0.014), 50.0);
	EXPECT_EQ(DanceEngine::points(-0.025), 40.0);
	EXPECT_EQ(DanceEngine::points(0.04), 30.0);
	EXPECT_EQ(DanceEngine::points(0.05), 20.0);
	EXPECT_EQ(DanceEngine::points(0.07), 15.0);
	EXPECT_EQ(DanceEngine::points(-0.1), 10.0);
	EXPECT_EQ(DanceEngine::points(0.14), 5.0);
}

TEST(DanceEngine, ScoresAHitWhenTheNoteHasPassed) {
	Player p(makeNotes({tap(0, 1.0), tap(1, 2.0)}));
	p.step(1.0, 0);
	EXPECT_EQ(p.engine.streak(), 1);
	EXPECT_EQ(p.engine.score(), 0.0);  // Not yet: the note is still in its window
	p.frame(1.2);
	EXPECT_EQ(p.engine.score(), 50.0);
	EXPECT_EQ(p.listener.passed, 1u);
	EXPECT_DOUBLE_EQ(p.engine.scoreFactor(), 10000.0 / 100.0);
}

TEST(DanceEngine, PressesOutsideTheWindowOrOnTheWrongPanelDoNotHit) {
	Player p(makeNotes({tap(0, 1.0)}));
	p.step(0.8, 0);   // Too early
	p.step(0.95, 1);  // Wrong panel
	EXPECT_EQ(p.engine.streak(), 0);
	p.step(1.1, 0);   // Late but in the window
	p.frame(1.5);
	EXPECT_EQ(p.engine.score(), 10.0);
	EXPECT_EQ(p.engine.streak(), 1);
}

TEST(DanceEngine, APressInTheFrameInWhichANoteLeavesItsWindowStillHits) {
	Player p(makeNotes({tap(0, 1.0), tap(1, 1.3)}));
	p.frame(0.9);
	// At 1.2 the first note (missed) leaves its window, and the second one is 100 ms ahead
	p.frame(1.2, {{1, true}});
	EXPECT_EQ(p.engine.streak(), 1);
	p.frame(1.5);
	EXPECT_EQ(p.engine.score(), 10.0);
}

TEST(DanceEngine, APressHitsTheClosestNoteInItsWindow) {
	Player p(makeNotes({tap(0, 1.0), tap(0, 1.1)}));
	p.step(1.09, 0);  // 90 ms after the first note, 10 ms before the second one
	p.frame(1.5);
	EXPECT_FALSE(p.engine.notes()[0].isHit);
	EXPECT_TRUE(p.engine.notes()[1].isHit);
	EXPECT_EQ(p.engine.score(), 50.0);
}

TEST(DanceEngine, AMissEndsTheStreak) {
	Player p(makeNotes({tap(0, 1.0), tap(1, 1.5), tap(2, 2.0)}));
	p.step(1.0, 0);
	p.step(1.5, 1);
	EXPECT_EQ(p.engine.streak(), 2);
	p.frame(2.5);
	EXPECT_EQ(p.engine.streak(), 0);
	EXPECT_EQ(p.engine.longestStreak(), 2);
	EXPECT_EQ(p.engine.score(), 100.0);
}

TEST(DanceEngine, AHoldScoresWhenHeldToTheEnd) {
	Player p(makeNotes({hold(0, 1.0, 2.0)}));
	p.frame(1.0, {{0, true}});
	p.frame(1.5);
	p.frame(2.0, {{0, false}});
	p.frame(2.3);
	EXPECT_EQ(p.engine.score(), 50.0);
	ASSERT_TRUE(p.engine.notes().front().releaseTime);
}

TEST(DanceEngine, ReleasingAHoldEarlyScoresNothing) {
	Player p(makeNotes({hold(0, 1.0, 2.0)}));
	p.frame(1.0, {{0, true}});
	p.frame(1.5, {{0, false}});
	EXPECT_EQ(p.engine.streak(), 0);
	p.frame(2.3);
	EXPECT_EQ(p.engine.score(), 0.0);
	EXPECT_EQ(*p.engine.notes().front().releaseTime, 1.5);
}

TEST(DanceEngine, AHoldReleasedWithinTheToleranceOfItsEndStillScores) {
	Player p(makeNotes({hold(0, 1.0, 2.0)}));
	p.frame(1.0, {{0, true}});
	p.frame(1.9, {{0, false}});  // 100 ms early: within maxTolerance (150 ms)
	EXPECT_EQ(p.engine.streak(), 1);
	p.frame(2.3);
	EXPECT_EQ(p.engine.score(), 50.0);
}

TEST(DanceEngine, SteppingOnAMineCostsPointsWithTheMissPenalty) {
	Player p(makeNotes({tap(0, 1.0), mine(1, 1.5)}));
	p.step(1.0, 0);
	p.step(1.5, 1);
	EXPECT_EQ(p.engine.streak(), 0);
	p.frame(2.0);
	EXPECT_EQ(p.engine.score(), 0.0);  // 50 for the tap, -50 for the mine
}

TEST(DanceEngine, StandingOnAPanelWhenItsMineComesCostsPoints) {
	Player p(makeNotes({mine(1, 1.5)}));
	p.frame(1.0, {{1, true}});
	p.frame(1.45);
	EXPECT_EQ(p.engine.score(), -50.0);
	p.frame(1.5);
	EXPECT_EQ(p.engine.score(), -50.0);  // Once
}

TEST(DanceEngine, MinesCostNothingWithoutTheMissPenalty) {
	Player p(makeNotes({mine(1, 1.5)}));
	p.engine.settings.missPenalty = false;
	p.step(1.5, 1);
	p.frame(2.0);
	EXPECT_EQ(p.engine.score(), 0.0);
}

TEST(DanceEngine, TheChartStandsStillDuringAStop) {
	Player p(makeNotes({tap(0, 3.0)}), {{1.0, 2.0}});
	EXPECT_EQ(p.frame(0.5), 0.5);
	EXPECT_EQ(p.frame(1.5), 1.0);
	EXPECT_EQ(p.frame(2.9), 1.0);
	EXPECT_EQ(p.listener.stops, 1u);
	EXPECT_EQ(p.frame(3.5), 1.5);
	EXPECT_EQ(p.frame(5.0), 3.0);  // The note, 2 s late in song time
	p.step(5.0, 0);
	p.frame(6.0);
	EXPECT_EQ(p.engine.score(), 50.0);
}

TEST(DanceEngine, ReportsEveryTenthStreak) {
	Notes notes;
	for (unsigned i = 0; i < 21; ++i) notes.push_back(makeNotes({tap(i % 4, 1.0 + 0.5 * i)}).front());
	Player p(notes);
	for (unsigned i = 0; i < 21; ++i) p.step(1.0 + 0.5 * i, i % 4);
	EXPECT_EQ(p.listener.bigStreaks, (std::vector<int>{10, 20}));
}

TEST(DanceEngine, ResetScoreForgetsScoreAndStreaks) {
	Player p(makeNotes({tap(0, 1.0), tap(0, 2.0)}));
	p.step(1.0, 0);
	p.frame(1.5);
	p.engine.resetScore();
	EXPECT_EQ(p.engine.score(), 0.0);
	EXPECT_EQ(p.engine.streak(), 0);
	EXPECT_EQ(p.engine.longestStreak(), 0);
	p.step(2.0, 0);
	p.frame(2.5);
	EXPECT_EQ(p.engine.score(), 50.0);
}
