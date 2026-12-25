#include "common.hh"

#include "game/util.hh"
#include "game/vocalengine.hh"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <optional>
#include <thread>

// VocalEngine driven by the tone sung at each time step, without microphones, audio, threads or config.

namespace {
	struct Sung { double begin, end; double midi; Note::Type type = Note::Type::NORMAL; };

	Note makeNote(double begin, double end, double midi, Note::Type type) {
		Note n;
		n.begin = begin;
		n.end = end;
		n.note = n.notePrev = static_cast<float>(midi);
		n.type = type;
		return n;
	}

	/// A vocal track as the song parsers leave it: notes, lines separated by SLEEP notes, score factor, times
	VocalTrack makeTrack(std::initializer_list<Sung> notes) {
		VocalTrack track("test");
		for (auto const& n: notes) track.notes.push_back(makeNote(n.begin, n.end, n.midi, n.type));
		double maxScore = 0.0;
		for (auto const& n: track.notes) maxScore += n.maxScore();
		track.m_scoreFactor = 1.0 / maxScore;
		track.beginTime = track.notes.front().begin;
		track.endTime = track.notes.back().end;
		return track;
	}

	Sung sleep(double begin, double end) { return {begin, end, 0.0, Note::Type::SLEEP}; }

	double freq(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

	Color const red(1.0f, 0.0f, 0.0f);

	/// Plays the role of Player and of the singing engine thread
	struct Singer {
		VocalTrack track;
		VocalEngine engine;
		unsigned rated = 0; ///< Lines rated (the feedback text is shown)
		explicit Singer(VocalTrack t): track(std::move(t)), engine(track, red, static_cast<std::size_t>(track.endTime / VocalEngine::TIMESTEP)) {}
		/// Sing what `midi` returns for each step's beginning time (NaN for silence), until the song time `until`
		void sing(double until, std::function<double(double)> const& midi) {
			while (engine.pos() < engine.pitch().size() && static_cast<double>(engine.pos()) * VocalEngine::TIMESTEP < until - 1e-9) {
				double m = midi(static_cast<double>(engine.pos()) * VocalEngine::TIMESTEP);
				std::optional<VocalEngine::Sung> sung;
				if (!std::isnan(m)) sung = VocalEngine::Sung{freq(m), -20.0};
				if (engine.update(sung)) ++rated;
			}
		}
		void sing(double until, double midi) { sing(until, [midi](double) { return midi; }); }
		void silence(double until) { sing(until, std::nan("")); }
	};
}

// Pitch

TEST(VocalEngine, SingingEveryNoteRightScoresFully) {
	Singer s(makeTrack({{0.0, 0.5, 60}, {0.5, 1.0, 64}, {1.0, 1.5, 67}}));
	s.sing(1.5, [](double t) { return t < 0.5 ? 60 : t < 1.0 ? 64 : 67; });
	EXPECT_NEAR(s.engine.score(), 1.0, 1e-9);
}

TEST(VocalEngine, SilenceScoresNothing) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.silence(1.0);
	EXPECT_EQ(s.engine.score(), 0.0);
}

TEST(VocalEngine, AnOctaveOffScoresFully) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.sing(1.0, 48);
	EXPECT_NEAR(s.engine.score(), 1.0, 1e-9);
}

TEST(VocalEngine, HalfASemitoneOffStillScoresFully) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.sing(1.0, 60.5);
	EXPECT_NEAR(s.engine.score(), 1.0, 1e-9);
}

TEST(VocalEngine, OneSemitoneOffScoresHalf) {
	// Between thresholdFull (0.5) and thresholdNonzero (1.5) the score falls linearly
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.sing(1.0, 61);
	EXPECT_NEAR(s.engine.score(), 0.5, 1e-9);
}

TEST(VocalEngine, TwoSemitonesOffScoresNothing) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.sing(1.0, 58);
	EXPECT_EQ(s.engine.score(), 0.0);
}

TEST(VocalEngine, HarderDifficultyIsStricter) {
	// The thresholds of GameDifficulty::PERFECT
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.engine.settings.thresholdFull = 0.2151;
	s.engine.settings.thresholdNonzero = 0.5;
	s.sing(1.0, 60.4);
	EXPECT_NEAR(s.engine.score(), (0.5 - 0.4) / (0.5 - 0.2151), 1e-6);
}

TEST(VocalEngine, SlideIsScoredAgainstItsEndNote) {
	// note is the pitch at the end of a slide, and the score uses it over the whole slide
	Singer s(makeTrack({{0.0, 1.0, 60, Note::Type::SLIDE}}));
	s.track.notes[0].notePrev = 57.0f;
	s.sing(1.0, 60);
	EXPECT_NEAR(s.engine.score(), 1.0, 1e-9);
}

// Timing and note types

TEST(VocalEngine, SingingHalfOfANoteScoresHalf) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.sing(0.5, 60);
	s.silence(1.0);
	EXPECT_NEAR(s.engine.score(), 0.5, 1e-9);
}

TEST(VocalEngine, SingingBetweenNotesScoresNothing) {
	Singer s(makeTrack({{0.0, 0.5, 60}, {1.0, 1.5, 60}}));
	s.sing(1.5, [](double t) { return t >= 0.5 && t < 1.0 ? 60 : std::nan(""); });
	EXPECT_EQ(s.engine.score(), 0.0);
}

TEST(VocalEngine, GoldenNotesCountDouble) {
	Singer s(makeTrack({{0.0, 1.0, 60}, {1.0, 2.0, 62, Note::Type::GOLDEN}}));
	s.silence(1.0);
	s.sing(2.0, 62);
	EXPECT_NEAR(s.engine.score(), 2.0 / 3.0, 1e-9);
}

TEST(VocalEngine, FreestyleScoresWhateverIsSung) {
	Singer s(makeTrack({{0.0, 1.0, 60, Note::Type::FREESTYLE}}));
	s.sing(1.0, 53.3);
	EXPECT_NEAR(s.engine.score(), 1.0, 1e-9);
}

TEST(VocalEngine, ScoreNeverExceedsOne) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.track.m_scoreFactor *= 2.0;  // As if the maximum were miscalculated
	s.sing(1.0, 60);
	EXPECT_EQ(s.engine.score(), 1.0);
}

// Stars, glow and line rating

TEST(VocalEngine, ANoteSungWellGetsAStarOfThePlayerColor) {
	Singer s(makeTrack({{0.0, 1.0, 60}, {1.0, 2.0, 62}}));
	s.sing(0.85, 60);  // 85 % of the first note
	s.silence(1.0);
	s.sing(1.7, 62);   // 70 % of the second one
	s.silence(2.0);
	ASSERT_EQ(s.track.notes[0].stars.size(), 1u);
	EXPECT_EQ(s.track.notes[0].stars[0].r, red.r);
	EXPECT_EQ(s.track.notes[1].stars.size(), 0u);
}

TEST(VocalEngine, NoteGlowsWhileItIsSungRight) {
	Singer s(makeTrack({{0.0, 1.0, 60}, {1.0, 2.0, 62}}));
	EXPECT_EQ(s.track.notes[0].power, 0.0f);
	s.sing(0.5, 60);
	EXPECT_EQ(s.track.notes[0].power, 1.0f);
	s.sing(1.5, 62);
	EXPECT_EQ(s.track.notes[0].power, 0.0f);  // Gone by
	EXPECT_EQ(s.track.notes[1].power, 1.0f);
}

TEST(VocalEngine, EachLineIsRatedWhenItEnds) {
	Singer s(makeTrack({{0.0, 1.0, 60}, sleep(1.0, 1.5), {1.5, 2.5, 62}, {2.5, 3.0, 64}}));
	EXPECT_LT(s.engine.prevLineScore(), 0.0);  // Nothing rated yet
	s.sing(1.0, 60);
	s.silence(1.5);  // The SLEEP note: the first line is over
	EXPECT_EQ(s.rated, 1u);
	EXPECT_NEAR(s.engine.prevLineScore(), 1.0, 1e-9);
	s.sing(2.5, 62);  // Half of the second line, then silence
	s.silence(3.0);
	EXPECT_EQ(s.rated, 2u);
	EXPECT_NEAR(s.engine.prevLineScore(), 2.0 / 3.0, 1e-9);
	EXPECT_NEAR(s.engine.score(), (1.0 + 1.0) / 2.5, 1e-9);
}

// Pitch history and activity

TEST(VocalEngine, KeepsWhatWasSungForDrawing) {
	Singer s(makeTrack({{0.0, 1.0, 60}}));
	s.sing(0.03, 69);
	s.silence(0.05);
	ASSERT_EQ(s.engine.pos(), 5u);
	EXPECT_NEAR(s.engine.pitch()[0].first, 440.0, 1e-9);
	EXPECT_EQ(s.engine.pitch()[0].second, -20.0);
	EXPECT_TRUE(std::isnan(s.engine.pitch()[3].first));
	EXPECT_EQ(s.engine.pitch()[3].second, -getInf());
}

TEST(VocalEngine, StopsAtTheEndOfTheSong) {
	Singer s(makeTrack({{0.0, 0.5, 60}}));
	s.sing(0.5, 60);
	ASSERT_EQ(s.engine.pos(), s.engine.pitch().size());
	EXPECT_FALSE(s.engine.update(VocalEngine::Sung{freq(60), -20.0}));
	EXPECT_EQ(s.engine.pos(), s.engine.pitch().size());
}

TEST(VocalEngine, ActivityFadesAfterSinging) {
	Singer s(makeTrack({{0.0, 5.0, 60}}));
	EXPECT_EQ(s.engine.activityTimer(), 0u);
	s.sing(0.01, 60);
	EXPECT_EQ(s.engine.activityTimer(), 1000u);
	s.silence(1.01);
	EXPECT_EQ(s.engine.activityTimer(), 900u);
}

// Run under ThreadSanitizer to check for data races; without it, it still checks that only final values are ever seen.
TEST(VocalEngine, CanBeDrawnWhileTheEngineScores) {
	// 200 lines of one note each, all sung right: every line is rated 1
	VocalTrack track("test");
	for (int line = 0; line < 200; ++line) {
		track.notes.push_back(makeNote(line, line + 0.5, 60.0, Note::Type::NORMAL));
		track.notes.push_back(makeNote(line + 0.5, line + 1.0, 0.0, Note::Type::SLEEP));
	}
	track.m_scoreFactor = 1.0 / 100.0;
	track.endTime = 200.0;
	VocalEngine engine(track, red, 20000);
	std::atomic<bool> start{false}, done{false};
	std::thread singing([&] {
		while (!start) std::this_thread::yield();
		while (engine.pos() < engine.pitch().size()) engine.update(VocalEngine::Sung{freq(60.0), -20.0});
		done = true;
	});
	bool pitchComplete = true, scoreRises = true, lineScoreFinal = true, active = true;
	double lastScore = 0.0;
	std::size_t checked = 0;
	start = true;
	for (bool last = false; !last; ) {
		last = done;
		std::size_t const pos = engine.pos();
		for (; checked < pos; ++checked) pitchComplete &= engine.pitch()[checked] == std::make_pair(freq(60.0), -20.0);
		double const score = engine.score();
		scoreRises &= score >= lastScore && score <= 1.0;
		lastScore = score;
		double const line = engine.prevLineScore();
		lineScoreFinal &= line == -1.0 || std::abs(line - 1.0) < 1e-6;
		active &= engine.activityTimer() == 1000 || checked == 0;
	}
	singing.join();
	EXPECT_EQ(checked, engine.pitch().size());
	EXPECT_TRUE(pitchComplete);
	EXPECT_TRUE(scoreRises);
	EXPECT_TRUE(lineScoreFinal);
	EXPECT_TRUE(active);
	EXPECT_NEAR(engine.score(), 1.0, 1e-9);
}
