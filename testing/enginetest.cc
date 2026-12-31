#include "common.hh"
#include "vocaltracks.hh"

#include "game/engine.hh"
#include "game/player.hh"

#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

// The singing engine driven by a simulated song position and simulated singers, without audio or microphones.

using namespace vocaltracks;

namespace {
	/// Sings the MIDI note that a function returns (NaN for silence)
	class ScriptedVoice: public ToneSource {
	  public:
		explicit ScriptedVoice(std::function<double()> midi): m_midi(std::move(midi)) {}
		std::string const& getId() const override { return m_id; }
		void prepare() override { m_prepared = true; }
		std::optional<VocalEngine::Sung> sung() override {
			if (!m_prepared) throw std::logic_error("The tone was read before the input was processed");
			double const midi = m_midi();
			if (std::isnan(midi)) return std::nullopt;
			return VocalEngine::Sung{freq(midi), -20.0};
		}

	  private:
		std::function<double()> m_midi;
		std::string m_id = "blue";
		bool m_prepared = false;
	};

	double const silence = std::numeric_limits<double>::quiet_NaN();

	/// A song being sung, and the position that the test gives it
	struct Session {
		std::list<VocalTrack> tracks;
		std::list<Player> players;
		std::atomic<double> position{0.0};
		Engine engine{players, [this] { return position.load(); }, Engine::Settings()};

		Player& addSinger(VocalTrack track, std::function<double()> midi) {
			tracks.push_back(std::move(track));
			return players.emplace_back(tracks.back(), std::make_unique<ScriptedVoice>(std::move(midi)));
		}
		/// Let the song play until `until`, as the engine thread would. Returns the number of steps done.
		unsigned play(double until) {
			position = until;
			unsigned steps = 0;
			while (engine.step() == 0.0) ++steps;
			return steps;
		}
	};

	/// Give the engine thread up to 10 s to do something
	void waitUntil(std::function<bool()> const& done) {
		auto const giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (!done() && std::chrono::steady_clock::now() < giveUp) std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	VocalTrack twoLines() { return makeTrack({{0.0, 1.0, 60.0}, sleep(1.0, 1.0), {1.0, 2.0, 64.0}}); }
}

TEST(Engine, DoesTheStepsTheSongHasReached) {
	Session session;
	Player& player = session.addSinger(twoLines(), [] { return silence; });
	EXPECT_EQ(session.play(0.005), 1u); // The step at 0
	EXPECT_EQ(session.play(0.005), 0u);
	EXPECT_EQ(session.play(0.015), 1u);
	EXPECT_EQ(session.play(0.105), 9u);
	EXPECT_EQ(player.m_engine.pos(), 11u);
}

TEST(Engine, WaitsForTheNextStepButNeverLong) {
	Session session;
	session.addSinger(twoLines(), [] { return silence; });
	session.play(0.004);
	EXPECT_NEAR(session.engine.step(), 0.006, 1e-9);
	session.position = -5.0; // Before the song begins
	EXPECT_DOUBLE_EQ(session.engine.step(), Engine::TIMESTEP);
}

TEST(Engine, WaitsWhileThePositionIsNotKnown) {
	Session session;
	Player& player = session.addSinger(twoLines(), [] { return 60.0; });
	session.position = std::numeric_limits<double>::quiet_NaN();
	EXPECT_DOUBLE_EQ(session.engine.step(), Engine::TIMESTEP);
	EXPECT_EQ(player.m_engine.pos(), 0u);
}

TEST(Engine, WaitsAfterSeekingBackwards) {
	Session session;
	Player& player = session.addSinger(twoLines(), [] { return 60.0; });
	session.play(0.505);
	double const score = player.m_engine.score();
	EXPECT_EQ(session.play(0.1), 0u);
	EXPECT_EQ(session.play(0.5), 0u);
	EXPECT_DOUBLE_EQ(player.m_engine.score(), score);
	EXPECT_EQ(session.play(0.515), 1u); // Goes on from where it was
}

TEST(Engine, LatencyDelaysTheSteps) {
	Session session;
	session.addSinger(twoLines(), [] { return silence; });
	session.engine.setSettings({0.1, {}});
	EXPECT_EQ(session.play(0.095), 0u);
	EXPECT_EQ(session.play(0.105), 1u);
	session.engine.setSettings({0.05, {}}); // Changed during the song
	EXPECT_EQ(session.play(0.105), 5u);
}

TEST(Engine, DifficultyChangesDuringTheSong) {
	Session session;
	// One semitone too high: half the points in normal difficulty, none in a stricter one
	Player& player = session.addSinger(makeTrack({{0.0, 2.0, 60.0}}), [] { return 61.0; });
	session.play(0.995);
	double const score = player.m_engine.score();
	EXPECT_NEAR(score, 0.25, 0.01);
	session.engine.setSettings({0.0, {0.2, 0.5}});
	session.play(2.5);
	EXPECT_NEAR(player.m_engine.score(), score, 1e-9);
}

TEST(Engine, SingingTheWholeSongRightGivesTheMaximum) {
	Session session;
	Player& player = session.addSinger(twoLines(), [&session] { return session.position < 1.0 ? 60.0 : 64.0; });
	for (int i = 0; i < 210; ++i) session.play(i * 0.01 + 0.005);
	EXPECT_NEAR(player.m_engine.score(), 1.0, 1e-6);
	EXPECT_GE(player.getScore(), 9999u);
	EXPECT_EQ(player.m_engine.pos(), 200u);
	EXPECT_EQ(player.getId(), "blue");
}

TEST(Engine, EachSingerIsScoredOnTheirOwnTrack) {
	Session session;
	Player& right = session.addSinger(makeTrack({{0.0, 1.0, 60.0}}), [] { return 60.0; });
	Player& other = session.addSinger(makeTrack({{0.0, 1.0, 66.0}}), [] { return 60.0; });
	Player& silent = session.addSinger(makeTrack({{0.0, 1.0, 60.0}}), [] { return silence; });
	session.play(1.5);
	EXPECT_NEAR(right.m_engine.score(), 1.0, 1e-6);
	EXPECT_EQ(other.m_engine.score(), 0.0);
	EXPECT_EQ(silent.m_engine.score(), 0.0);
	EXPECT_GT(right.activity(), 0.0f);
	EXPECT_EQ(silent.activity(), 0.0f);
}

TEST(Engine, FeedbackShowsWhenALineIsRated) {
	Session session;
	Player& player = session.addSinger(twoLines(), [] { return 60.0; });
	session.play(0.5);
	EXPECT_EQ(player.feedback(), 0.0);
	session.play(1.5);
	EXPECT_GT(player.feedback(), 0.0);
	EXPECT_NEAR(player.m_engine.prevLineScore(), 1.0, 0.02);
}

TEST(Engine, TheThreadFollowsTheSongUntilItIsKilled) {
	Session session;
	Player& player = session.addSinger(twoLines(), [] { return 60.0; });
	session.position = 0.505;
	session.engine.start();
	waitUntil([&player] { return player.m_engine.pos() >= 51; });
	session.engine.kill();
	EXPECT_EQ(player.m_engine.pos(), 51u);
	session.position = 1.5;
	EXPECT_EQ(player.m_engine.pos(), 51u);
}

TEST(Engine, AFailingSingerStopsTheScoringNotTheGame) {
	Session session;
	std::atomic<unsigned> calls{0};
	Player& player = session.addSinger(twoLines(), [&calls]() -> double {
		if (++calls < 3) return 60.0;
		throw std::runtime_error("Microphone unplugged");
	});
	session.position = 1.0;
	session.engine.start();
	waitUntil([&calls] { return calls >= 3; });
	session.engine.kill();
	EXPECT_EQ(calls, 3u);
	EXPECT_EQ(player.m_engine.pos(), 2u);
}
