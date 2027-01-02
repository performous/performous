#include "common.hh"

#include "game/analyzer.hh"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

// Phones that are microphones find the pitch themselves, in data/themes/default/www/js/mic-worklet.js. It must hear what
// the Analyzer hears, so that they score like wired microphones: both get the same audio here, and are read as often.

#ifdef NODE_EXECUTABLE
namespace {
	constexpr double tau = 6.283185307179586;

	struct Reading {
		double freq = 0.0, db = -200.0;  ///< No tone
	};

	/// Eight seconds that go through what singing does: glides over the whole range with vibrato, louder and quieter,
	/// with noise and with pauses, and then two voices at once
	std::vector<float> singing(double rate) {
		std::vector<float> out(static_cast<std::size_t>(8.0 * rate));
		std::mt19937 rng(1);
		double phase = 0.0, second = 0.0;
		for (std::size_t i = 0; i < out.size(); ++i) {
			double const t = static_cast<double>(i) / rate;
			double const f = 70.0 * std::pow(2.0, 1.9 - 1.9 * std::cos(tau * t / 8.0) + 0.04 * std::sin(tau * 5.5 * t));
			phase += f / rate;
			second += 330.0 / rate;
			double s = 0.0;
			for (int n = 1; n <= 8; ++n) s += std::sin(tau * n * phase) / n;
			if (t > 6.0) s += std::sin(tau * second) + 0.5 * std::sin(tau * 2.0 * second);
			double const level = std::fmod(t, 1.0) > 0.85 ? 0.0 : 0.02 + 0.1 * (1.0 + std::sin(tau * t / 3.0));
			out[i] = static_cast<float>(level * s + 0.01 * (static_cast<double>(rng()) / 4294967296.0 - 0.5));
		}
		return out;
	}

	/// The game's: a reading every 10 ms, as the singing engine takes them
	std::vector<Reading> gameReadings(std::vector<float> const& samples, double rate) {
		Analyzer analyzer(rate, "test");
		std::vector<Reading> result;
		auto const block = std::lround(rate / 100.0);
		for (auto it = samples.begin(); samples.end() - it >= block; it += block) {
			analyzer.input(it, it + block);
			analyzer.process();
			Tone const* tone = analyzer.findTone();
			result.push_back(tone ? Reading{tone->freq, tone->stabledb} : Reading{});
		}
		// The phone's start when there is enough audio to analyse
		result.erase(result.begin(), result.begin() + (static_cast<long>(FFT_N) + block - 1) / block - 1);
		return result;
	}

	std::vector<Reading> phoneReadings(std::vector<float> const& samples, double rate) {
		auto const base = std::filesystem::temp_directory_path() / ("performous-micworklet-" + std::to_string(std::random_device{}()));
		auto const in = base.string() + ".in", out = base.string() + ".out";
		std::ofstream(in, std::ios::binary).write(reinterpret_cast<char const*>(samples.data()), static_cast<std::streamsize>(samples.size() * sizeof(float)));
		std::string const command = "\"" NODE_EXECUTABLE "\" \"" MIC_WORKLET_DRIVER "\" \"" MIC_WORKLET "\" " + std::to_string(std::lround(rate)) + " \"" + in + "\" \"" + out + "\"";
		EXPECT_EQ(0, std::system(command.c_str())) << command;
		std::vector<Reading> result;
		{
			std::ifstream file(out);
			for (Reading r; file >> r.freq >> r.db;) result.push_back(r);
		}
		std::filesystem::remove(in);
		std::filesystem::remove(out);
		return result;
	}

	void compare(double rate) {
		auto const samples = singing(rate);
		auto const game = gameReadings(samples, rate), phone = phoneReadings(samples, rate);
		ASSERT_THAT(phone.size(), testing::AllOf(Ge(game.size() - 1), Le(game.size())));  // The last samples may not fill a block of 128
		unsigned sung = 0, different = 0;
		for (std::size_t i = 0; i < phone.size(); ++i) {
			Reading const &g = game[i], &p = phone[i];
			if (g.freq > 0.0) ++sung;
			if ((g.freq > 0.0) != (p.freq > 0.0)) ++different;
			else if (g.freq > 0.0 && (std::abs(1200.0 * std::log2(p.freq / g.freq)) > 1.0 || std::abs(p.db - g.db) > 0.1)) ++different;
		}
		EXPECT_THAT(sung, Gt(phone.size() / 2));
		// None on x86; compilers for other processors may round the C++ differently, which can tip a close call
		EXPECT_THAT(different, Le(phone.size() / 100)) << "of " << phone.size() << " readings";
	}
}

TEST(UnitTest_MicWorklet, hears_what_the_game_hears_48000) { compare(48000.0); }
TEST(UnitTest_MicWorklet, hears_what_the_game_hears_44100) { compare(44100.0); }
TEST(UnitTest_MicWorklet, hears_what_the_game_hears_16000) { compare(16000.0); }  // Bluetooth headsets
#else
TEST(UnitTest_MicWorklet, hears_what_the_game_hears) { GTEST_SKIP() << "Node.js was not found"; }
#endif
