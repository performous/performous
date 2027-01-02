#include "common.hh"

#include "game/keychanger.hh"

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {
	constexpr double RATE = 48000.0;
	constexpr double TWO_PI = 6.28318530717958647693;
	using Music = std::function<float(std::size_t frame)>;

	/// Play music the way Music::operator() does, calling `before` ahead of each block
	std::vector<float> play(KeyChanger& changer, Music const& music, std::size_t frames, std::size_t block = 480,
	  std::function<void(std::size_t frame)> const& before = [](std::size_t) {}) {
		std::vector<float> input(2 * (frames + KeyChanger::LATENCY)), out(2 * frames);
		for (std::size_t i = 0; i < input.size() / 2; ++i) input[2 * i] = input[2 * i + 1] = music(i);
		changer.reset();
		changer.feed(input.data(), KeyChanger::LATENCY);
		for (std::size_t pos = 0; pos < frames; pos += block) {
			before(pos);
			changer.process(&input[2 * (pos + KeyChanger::LATENCY)], &input[2 * pos], &out[2 * pos], std::min(block, frames - pos));
		}
		return out;
	}

	Music tone(double freq) {
		return [freq](std::size_t i) { return static_cast<float>(0.5 * std::sin(TWO_PI * freq * static_cast<double>(i) / RATE)); };
	}

	/// Amplitude of a frequency in the left channel from a frame on, over one second
	double level(std::vector<float> const& audio, double freq, std::size_t from) {
		double re = 0.0, im = 0.0;
		std::size_t const frames = 48000;
		for (std::size_t i = 0; i < frames; ++i) {
			double const phase = TWO_PI * freq * static_cast<double>(i) / RATE;
			double const window = 1.0 - std::cos(TWO_PI * static_cast<double>(i) / static_cast<double>(frames));
			re += window * audio[2 * (from + i)] * std::cos(phase);
			im += window * audio[2 * (from + i)] * std::sin(phase);
		}
		return 2.0 * std::hypot(re, im) / static_cast<double>(frames);
	}
}

TEST(KeyChanger, OriginalKeyIsUntouched) {
	KeyChanger changer;
	auto const out = play(changer, tone(440.0), 20000);
	auto const music = tone(440.0);
	for (std::size_t i = 0; i < 20000; ++i) ASSERT_EQ(out[2 * i], music(i)) << i;
}

TEST(KeyChanger, ShiftsBySemitones) {
	for (int key = -KeyChanger::MAX_KEY; key <= KeyChanger::MAX_KEY; ++key) {
		for (double freq: {110.0, 440.0, 3000.0}) {
			KeyChanger changer;
			changer.setKey(key);
			auto const out = play(changer, tone(freq), 60000);
			EXPECT_NEAR(level(out, freq * std::pow(2.0, key / 12.0), 6000), 0.5, 0.03) << "key " << key << ", " << freq << " Hz";
		}
	}
}

TEST(KeyChanger, LimitsTheKey) {
	KeyChanger changer;
	changer.setKey(9);
	EXPECT_EQ(changer.key(), KeyChanger::MAX_KEY);
	changer.setKey(-9);
	EXPECT_EQ(changer.key(), -KeyChanger::MAX_KEY);
}

TEST(KeyChanger, KeepsTheTiming) {
	// Tone bursts of 200 ms every 500 ms must stay in place
	Music const bursts = [](std::size_t i) { return i % 24000 < 9600 ? tone(500.0)(i) : 0.0f; };
	for (int key: {-5, -2, 1, 2, 5}) {
		KeyChanger changer;
		changer.setKey(key);
		auto const out = play(changer, bursts, 240000);
		for (std::size_t burst = 24000; burst < 240000; burst += 24000) {
			double sum = 0.0, moment = 0.0;
			for (std::size_t i = burst - 7000; i < burst + 16600 && i < 240000; ++i) {
				double const sample = out[2 * i];
				double const energy = sample * sample;
				sum += energy;
				moment += energy * static_cast<double>(i);
			}
			EXPECT_NEAR(moment / sum, static_cast<double>(burst + 4800), 0.02 * RATE) << "key " << key << ", burst at " << burst;
		}
	}
}

TEST(KeyChanger, BlockSizeDoesNotMatter) {
	KeyChanger a, b;
	a.setKey(3);
	b.setKey(3);
	auto const small = play(a, tone(330.0), 30000, 64), large = play(b, tone(330.0), 30000, 5000);
	for (std::size_t i = 0; i < small.size(); ++i) ASSERT_NEAR(small[i], large[i], 1e-6f) << i;
}

TEST(KeyChanger, ChangesWithoutClicks) {
	KeyChanger changer;
	auto const out = play(changer, tone(220.0), 96000, 480, [&](std::size_t frame) {
		if (frame % 9600 == 0) changer.setKey(std::vector<int>{0, 1, 2, 0, -3, -2, 0, 5, -5, 0}[frame / 9600]);
	});
	// A 220 Hz tone at 0.5 moves 0.0144 per frame, and 0.0192 when 5 semitones up
	for (std::size_t i = 1; i < 96000; ++i) ASSERT_LT(std::abs(out[2 * i] - out[2 * i - 2]), 0.03f) << i;
	// Back in the original key it is the original again
	auto const music = tone(220.0);
	for (std::size_t i = 90000; i < 96000; ++i) ASSERT_EQ(out[2 * i], music(i)) << i;
}
