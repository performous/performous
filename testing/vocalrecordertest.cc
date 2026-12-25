#include "common.hh"
#include "gamereplay.hh"
#include "vocaltracks.hh"

#include "game/player.hh"
#include "game/vocalrecorder.hh"

#include <nlohmann/json.hpp>

#include <cmath>
#include <memory>
#include <optional>
#include <string>

using namespace vocaltracks;

namespace {
	/// Records what is sung to a VocalEngine
	struct Session {
		VocalTrack track = makeTrack({{0.0, 0.1, 60.0}, sleep(0.1, 0.1), {0.1, 0.3, 62.0}});
		VocalEngine engine{track, Color(), 30};
		VocalRecorder recorder;
		void sing(unsigned steps, std::optional<double> midi) {
			std::optional<VocalEngine::Sung> sung;
			if (midi) sung = VocalEngine::Sung{freq(*midi), -20.0};
			while (steps--) { bool const rated = engine.update(sung); recorder.step(engine, sung, rated); }
		}
	};

	/// Drifts around the notes, with pauses
	class WanderingVoice: public ToneSource {
	  public:
		std::string const& getId() const override { return m_id; }
		void prepare() override {}
		std::optional<VocalEngine::Sung> sung() override {
			++m_step;
			if (m_step % 37 < 5) return std::nullopt;
			return VocalEngine::Sung{freq(61.0 + 1.7 * std::sin(m_step * 0.05)), -20.0};
		}

	  private:
		std::string m_id = "red";
		unsigned m_step = 0;
	};
}

TEST(VocalRecorder, RecordsTonesAndSilenceInOrder) {
	Session session;
	session.sing(3, std::nullopt);
	session.sing(2, 69.0);
	session.sing(1, std::nullopt);
	EXPECT_EQ(session.recorder.entries(), nlohmann::json::parse(R"([["t", 0.5, 1.5], ["q", 3], ["n", 440.0, 440.0], ["q", 1]])"));
}

TEST(VocalRecorder, ThresholdsAreRecordedWhenTheyChange) {
	Session session;
	session.sing(1, std::nullopt);
	session.engine.settings = {0.2, 0.5};
	session.sing(2, std::nullopt);
	EXPECT_EQ(session.recorder.entries(), nlohmann::json::parse(R"([["t", 0.5, 1.5], ["q", 1], ["t", 0.2, 0.5], ["q", 2]])"));
}

TEST(VocalRecorder, StateIsRecordedAtIntervalsWhenItChanges) {
	Session session;
	session.sing(20, 60.0);
	auto const e = session.recorder.entries();
	ASSERT_GE(e.size(), 3u);
	EXPECT_EQ(e[1].size(), 1u + VocalRecorder::STATE_STEPS);  // The tones before the first state
	EXPECT_EQ(e[2][0], "s");
	EXPECT_NEAR(e[2][1].get<double>(), 1.0 / 3.0, 1e-6);  // The first note is a third of the song
}

TEST(VocalRecorder, NothingIsScoredInSilence) {
	Session session;
	session.sing(5, std::nullopt);
	for (auto const& e: session.recorder.entries()) EXPECT_NE(e[0], "s");
}

TEST(VocalRecorder, ChartContainsOnlyWhatTheRulesRead) {
	auto track = makeTrack({{0.0, 1.0, 60.0}, {1.0, 2.0, 62.0, Note::Type::GOLDEN}});
	track.notes[0].syllable = "secret";
	EXPECT_EQ(vocalTrackToJson(track), nlohmann::json::parse(
	  R"({"notes": [[0.0, 1.0, 60.0, 60.0, ":"], [1.0, 2.0, 62.0, 62.0, "*"]], "scoreFactor": 0.3333333333333333, "endTime": 2.0})"));
}

TEST(VocalRecorder, AReportReplaysTheSame) {
	auto track = makeTrack({{0.2, 1.0, 60.0}, {1.0, 1.6, 62.0, Note::Type::GOLDEN}, sleep(1.6, 2.0), {2.0, 3.0, 61.0}, {3.1, 4.0, 0.0, Note::Type::FREESTYLE}});
	Player player(track, std::make_unique<WanderingVoice>());
	for (unsigned i = 0; i < 390; ++i) {
		player.update(i < 200 ? VocalEngine::Settings() : VocalEngine::Settings{0.2, 0.5});
	}
	ASSERT_GT(player.getScore(), 1000u);
	// Through text, as in a file
	auto const report = nlohmann::json::parse(nlohmann::json{{"players", nlohmann::json::array({player.report()})}}.dump());
	auto const r = replayPlayer(report, report.at("players").at(0), 0.0);
	EXPECT_EQ(r.frames, 390u);
	EXPECT_GT(r.checks, 10u);
	EXPECT_EQ(r.mismatches, 0u);
	for (auto const& m: r.firstMismatches) ADD_FAILURE() << m;
	EXPECT_DOUBLE_EQ(r.finalScore, player.getScore());
}
