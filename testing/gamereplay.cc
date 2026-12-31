#include "gamereplay.hh"

#include "game/animvalue.hh"
#include "game/danceengine.hh"
#include "game/engine.hh"
#include "game/guitarengine.hh"
#include "game/player.hh"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
	Time g_now;
	Time replayClock() { return g_now; }

	struct ClockOverride {
		ClockOverride() { g_now = Time(); animclock::now = &replayClock; }
		~ClockOverride() { animclock::now = &animclock::realNow; }
	};

	void setWall(double wall) { g_now = Time() + std::chrono::duration_cast<Clock::duration>(Seconds(wall)); }

	using Difficulty = GuitarEngine::Difficulty;

	GuitarEngine::Settings settingsOf(nlohmann::json const& s) {
		GuitarEngine::Settings out;
		out.missPenalty = s.at("game/instrument_miss_penalty").get<bool>();
		out.missVolumePercent[to_underlying(Difficulty::KIDS)] = s.at("audio/miss_volume_kids").get<unsigned>();
		out.missVolumePercent[to_underlying(Difficulty::SUPAEASY)] = s.at("audio/miss_volume_easy").get<unsigned>();
		out.missVolumePercent[to_underlying(Difficulty::EASY)] = s.at("audio/miss_volume_medium").get<unsigned>();
		out.missVolumePercent[to_underlying(Difficulty::MEDIUM)] = s.at("audio/miss_volume_hard").get<unsigned>();
		out.missVolumePercent[to_underlying(Difficulty::AMAZING)] = s.at("audio/miss_volume_expert").get<unsigned>();
		return out;
	}

	InstrumentTrack trackOf(nlohmann::json const& chart) {
		InstrumentTrack track(chart.at("track").get<std::string>());
		for (auto const& [pitch, notes]: chart.at("notes").items()) {
			Durations& d = track.nm[static_cast<unsigned>(std::stoul(pitch))];
			for (auto const& n: notes) d.push_back(Duration(n[0].get<double>(), n[1].get<double>()));
		}
		return track;
	}

	struct State {
		double score = 0.0, starmeter = 0.0;
		int streak = 0, longestStreak = 0;
	};

	Notes danceNotesOf(nlohmann::json const& chart) {
		Notes out;
		for (auto const& n: chart.at("notes")) {
			Note note;
			note.begin = n[0].get<double>();
			note.end = n[1].get<double>();
			note.note = static_cast<float>(n[2].get<unsigned>());
			note.type = Note::Type(n[3].get<std::string>().at(0));
			out.push_back(note);
		}
		return out;
	}

	/// Replay a dance player through DanceEngine: everything must be equal (no animated values or randomness)
	ReplayResult replayDance(nlohmann::json const& report, nlohmann::json const& player) {
		DanceEngine::Stops stops;
		for (auto const& s: report.at("song").at("stops")) stops.emplace_back(s[0].get<double>(), s[1].get<double>());
		DanceEngine::Listener listener;
		DanceEngine engine(listener, stops);
		engine.settings.missPenalty = player.at("settings").at("game/instrument_miss_penalty").get<bool>();

		ReplayResult result;
		State expected;
		bool frameOpen = false;
		double frameTime = 0.0;
		auto compare = [&](State const& want, char const* where, std::size_t index) {
			++result.checks;
			result.maxScoreDiff = std::max(result.maxScoreDiff, std::abs(engine.score() - want.score) / std::max(1.0, std::abs(want.score)));
			// Scores are sums of whole points: equal, but compared as floating point values
			bool const sameScore = std::abs(engine.score() - want.score) <= 1e-12 * std::max(1.0, std::abs(want.score));
			if (sameScore && engine.streak() == want.streak && engine.longestStreak() == want.longestStreak) return;
			if (result.mismatches++ < 5) {
				result.firstMismatches.push_back(fmt::format(
				  "entry {} ({}) at chart time {:.3f}: score {} vs recorded {}, streak {}/{} vs {}/{}",
				  index, where, frameTime, engine.score(), want.score, engine.streak(), engine.longestStreak(),
				  want.streak, want.longestStreak));
			}
		};
		auto endFrame = [&](std::size_t index, bool stateFollows) {
			if (!frameOpen) return;
			engine.update(frameTime);
			frameOpen = false;
			if (!stateFollows) compare(expected, "frame", index);
		};
		auto const& entries = player.at("events");
		for (std::size_t i = 0; i < entries.size(); ++i) {
			auto const& e = entries[i];
			std::string const type = e[0].get<std::string>();
			if (type == "f") {
				endFrame(i, false);
				frameTime = engine.beginFrame(e[1].get<double>());
				frameOpen = true;
				++result.frames;
			} else if (type == "i") {
				engine.input(frameTime, e[1].get<unsigned>(), e[2].get<double>() != 0.0);
			} else if (type == "s") {
				endFrame(i, true);
				expected = {e[1].get<double>(), 0.0, e[2].get<int>(), e[3].get<int>()};
				compare(expected, "state", i);
			} else if (type == "c") {
				engine.setNotes(danceNotesOf(player.at("charts").at(e[1].get<std::size_t>())));
			} else if (type == "j") {
				engine.resetScore();
			} else {
				throw std::runtime_error("Unknown entry type " + type);
			}
		}
		endFrame(entries.size(), false);
		result.finalScore = engine.score();
		result.longestStreak = engine.longestStreak();
		return result;
	}

	/// Sings the tones of a recording, one per time step
	class RecordedVoice: public ToneSource {
	  public:
		explicit RecordedVoice(std::vector<std::optional<double>> const& tones): m_tones(tones) {}
		std::string const& getId() const override { return m_id; }
		void prepare() override {}
		std::optional<VocalEngine::Sung> sung() override {
			auto const& tone = m_tones.at(m_pos++);
			if (!tone) return std::nullopt;
			return VocalEngine::Sung{*tone, 0.0};  // The level is only for drawing
		}

	  private:
		std::vector<std::optional<double>> const& m_tones;
		std::string m_id = "blue";
		std::size_t m_pos = 0;
	};

	VocalTrack vocalTrackOf(nlohmann::json const& chart) {
		VocalTrack track("replay");
		for (auto const& n: chart.at("notes")) {
			Note note;
			note.begin = n[0].get<double>();
			note.end = n[1].get<double>();
			note.note = n[2].get<float>();
			note.notePrev = n[3].get<float>();
			note.type = Note::Type(n[4].get<std::string>().at(0));
			track.notes.push_back(note);
		}
		track.m_scoreFactor = chart.at("scoreFactor").get<double>();
		track.endTime = chart.at("endTime").get<double>();
		return track;
	}

	bool sameEntry(nlohmann::json const& a, nlohmann::json const& b) {
		if (a.size() != b.size() || a[0] != b[0]) return false;
		for (std::size_t i = 1; i < a.size(); ++i)
			if (std::abs(a[i].get<double>() - b[i].get<double>()) > 1e-9 * std::max(1.0, std::abs(b[i].get<double>()))) return false;
		return true;
	}

	/// Replay a singer through the singing engine: the game's code records it again, and both recordings must be the same
	ReplayResult replayVocals(nlohmann::json const& player) {
		auto const& recorded = player.at("events");
		// The tone of each time step, and the settings that change before some of them
		std::vector<std::optional<double>> tones;
		std::vector<std::pair<std::size_t, Engine::Settings>> settings;
		for (auto const& e: recorded) {
			std::string const type = e[0].get<std::string>();
			if (type == "t") settings.push_back({tones.size(), {0.0, {e[1].get<double>(), e[2].get<double>()}}});
			else if (type == "n") for (std::size_t i = 1; i < e.size(); ++i) tones.push_back(e[i].get<double>());
			else if (type == "q") tones.resize(tones.size() + e[1].get<std::size_t>());
			else if (type != "s") throw std::runtime_error("Unknown entry type " + type);
		}

		VocalTrack track = vocalTrackOf(player.at("charts").at(0));
		std::list<Player> singers;
		Player& singer = singers.emplace_back(track, std::make_unique<RecordedVoice>(tones));
		double position = 0.0;
		Engine engine(singers, [&position] { return position; }, Engine::Settings());
		ReplayResult result;
		auto nextSettings = settings.begin();
		for (std::size_t i = 0; i < tones.size(); ++i) {
			for (; nextSettings != settings.end() && nextSettings->first == i; ++nextSettings) engine.setSettings(nextSettings->second);
			position = (static_cast<double>(i) + 0.5) * Engine::TIMESTEP;
			if (engine.step() != 0.0) throw std::runtime_error("The singing engine did not do a time step that the song has reached");
			++result.frames;
		}

		auto const replayed = singer.report().at("events");
		for (std::size_t i = 0; i < std::max(recorded.size(), replayed.size()); ++i) {
			nlohmann::json const want = i < recorded.size() ? recorded[i] : nlohmann::json::array({"nothing"});
			nlohmann::json const got = i < replayed.size() ? replayed[i] : nlohmann::json::array({"nothing"});
			if (want[0] == "s") {
				++result.checks;
				if (got[0] == "s") result.maxScoreDiff = std::max(result.maxScoreDiff, std::abs(got[1].get<double>() - want[1].get<double>()));
			}
			if (sameEntry(got, want)) continue;
			if (result.mismatches++ < 5) result.firstMismatches.push_back(fmt::format("entry {}: {} vs recorded {}", i, got.dump(), want.dump()));
		}
		result.finalScore = singer.getScore();
		return result;
	}
}

ReplayResult replayPlayer(nlohmann::json const& report, nlohmann::json const& player, double scoreTolerance) {
	if (player.at("instrument").get<std::string>() == "dance") return replayDance(report, player);
	if (player.at("instrument").get<std::string>() == "vocals") return replayVocals(player);
	ClockOverride clock;  // Before the engine: its AnimValues read the clock when constructed
	GuitarEngine::Listener listener;
	bool const drums = player.at("instrument").get<std::string>() == "drums";
	GuitarEngine engine(listener, drums, player.at("proMode").get<bool>(), report.at("song").at("hasBRE").get<bool>());
	engine.settings = settingsOf(player.at("settings"));
	std::deque<InstrumentTrack> tracks;  // Stable addresses: the engine points into them
	for (auto const& c: player.at("charts")) tracks.push_back(trackOf(c));
	double nextNoise = 0.0;
	engine.whammyNoise = [&nextNoise] { return nextNoise; };

	ReplayResult result;
	State expected;   // Last state recorded
	bool frameOpen = false;
	double frameTime = 0.0;
	auto compare = [&](State const& want, char const* where, std::size_t index) {
		++result.checks;
		result.maxScoreDiff = std::max(result.maxScoreDiff, std::abs(engine.score() - want.score) / std::max(1.0, std::abs(want.score)));
		result.maxStarmeterDiff = std::max(result.maxStarmeterDiff, std::abs(engine.starmeter() - want.starmeter) / std::max(1.0, std::abs(want.starmeter)));
		auto close = [](double a, double b, double tol) { return std::abs(a - b) <= tol * std::max(1.0, std::abs(b)); };
		bool ok = close(engine.score(), want.score, scoreTolerance) && close(engine.starmeter(), want.starmeter, 1e-12)
		  && engine.streak() == want.streak && engine.longestStreak() == want.longestStreak;
		if (ok) return;
		if (result.mismatches++ < 5) {
			result.firstMismatches.push_back(fmt::format(
			  "entry {} ({}) at song time {:.3f}: score {} vs recorded {}, streak {}/{} vs {}/{}, star meter {} vs {}",
			  index, where, frameTime, engine.score(), want.score, engine.streak(), engine.longestStreak(),
			  want.streak, want.longestStreak, engine.starmeter(), want.starmeter));
		}
	};
	// A frame ends with the engine's update. Its state is recorded right after when it changed,
	// otherwise it must still be the last one recorded (checked before drawing changes anything).
	auto endFrame = [&](std::size_t index, bool stateFollows) {
		if (!frameOpen) return;
		engine.update(frameTime);
		frameOpen = false;
		if (!stateFollows) compare(expected, "frame", index);
	};

	auto const& entries = player.at("events");
	for (std::size_t i = 0; i < entries.size(); ++i) {
		auto const& e = entries[i];
		std::string const type = e[0].get<std::string>();
		if (type == "f") {
			endFrame(i, false);
			frameTime = e[1].get<double>();
			setWall(e[2].get<double>());
			engine.beginFrame(frameTime);
			frameOpen = true;
			++result.frames;
		} else if (type == "p") {
			engine.setPressed(e[1].get<unsigned>(), e[2].get<bool>());
		} else if (type == "i") {
			input::Event ev;
			ev.button = input::ButtonId(e[1].get<unsigned>());
			ev.value = e[2].get<double>();
			// Recorded whammy = (1 + value + 2 * noise) / 4
			nextNoise = (4.0 * e[3].get<double>() - 1.0 - ev.value) / 2.0;
			engine.input(frameTime, ev);
		} else if (type == "s") {
			endFrame(i, true);
			expected = {e[1].get<double>(), e[4].get<double>(), e[2].get<int>(), e[3].get<int>()};
			compare(expected, "state", i);
		} else if (type == "d") {
			endFrame(i, false);
			setWall(e[2].get<double>());
			engine.correctness().get();  // Drawing reads it (and the screen right after), which moves the animation
		} else if (type == "c") {
			auto const index = e[1].get<std::size_t>();
			auto const& chart = player.at("charts").at(index);
			if (!engine.setDifficulty(tracks.at(index), Difficulty(chart.at("level").get<int>())))
				throw std::runtime_error("Recorded difficulty not available in the recorded chart");
		} else if (type == "j") {
			engine.resetScore();
		} else {
			throw std::runtime_error("Unknown entry type " + type);
		}
	}
	endFrame(entries.size(), false);
	result.finalScore = engine.score();
	result.longestStreak = engine.longestStreak();
	return result;
}
