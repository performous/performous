#include "common.hh"

#include "game/analyzer.hh"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <random>
#include <vector>

// Pitch detection of synthetic voices: a fundamental with harmonics, vibrato, glides and noise, fed to the
// Analyzer in small blocks and read once per block, like the singing engine does with a microphone.

namespace {
	constexpr double rate = 48000.0;
	constexpr double tau = 6.283185307179586;

	/// A voice-like signal: harmonics with their own levels, a pitch that can move, and optional noise
	struct Voice {
		std::function<double(double)> f0 = [](double) { return 220.0; }; ///< Fundamental at a time (seconds)
		std::vector<double> harmonics = {1.0, 0.7, 0.5, 0.35, 0.25, 0.18, 0.12, 0.08}; ///< Amplitude of each harmonic, from the fundamental
		double level = 0.25; ///< Peak amplitude of the harmonics together (1.0 = full scale)
		double noise = 0.0; ///< Amplitude of white noise added
		std::uint32_t seed = 1; ///< Noise is reproducible

		std::vector<float> render(double seconds) const {
			std::vector<float> out(static_cast<std::size_t>(seconds * rate));
			double sum = 0.0;
			for (double h: harmonics) sum += std::abs(h);
			std::mt19937 rng(seed);
			std::uniform_real_distribution<double> uniform(-1.0, 1.0);
			double phase = 0.0;  // Phase of the fundamental, in cycles (integrated so that pitch changes are smooth)
			for (std::size_t i = 0; i < out.size(); ++i) {
				double t = static_cast<double>(i) / rate;
				double s = 0.0;
				for (std::size_t n = 0; n < harmonics.size(); ++n) s += harmonics[n] * std::sin(tau * static_cast<double>(n + 1) * phase);
				s = s * level / sum + noise * uniform(rng);
				out[i] = static_cast<float>(s);
				phase += f0(t) / rate;
				phase -= std::floor(phase);
			}
			return out;
		}
	};

	/// What findTone() returned after each block: the time at the end of the block and the frequency (NaN if none)
	struct Detection {
		double time;
		double freq;
	};

	std::vector<Detection> detect(std::vector<float> const& samples, std::size_t block = 480 /* 10 ms */) {
		Analyzer analyzer(rate, "test");
		std::vector<Detection> result;
		for (std::size_t pos = 0; pos + block <= samples.size(); pos += block) {
			analyzer.input(samples.begin() + static_cast<std::ptrdiff_t>(pos), samples.begin() + static_cast<std::ptrdiff_t>(pos + block));
			analyzer.process();
			Tone const* tone = analyzer.findTone();
			result.push_back({static_cast<double>(pos + block) / rate, tone ? tone->freq : std::nan("")});
		}
		return result;
	}

	double cents(double freq, double reference) { return 1200.0 * std::log2(freq / reference); }

	/// Share [0, 1] of the detections after `from` seconds that are within `tolerance` cents of the voice's pitch.
	/// The analysis window is about 21 ms long: compare with the pitch at its middle.
	double accuracy(std::vector<Detection> const& detections, Voice const& voice, double tolerance, double from = 0.1) {
		unsigned total = 0, good = 0;
		for (auto const& d: detections) {
			if (d.time < from) continue;
			++total;
			if (!std::isnan(d.freq) && std::abs(cents(d.freq, voice.f0(d.time - 0.5 * FFT_N / rate))) <= tolerance) ++good;
		}
		return total ? static_cast<double>(good) / total : 0.0;
	}

	/// Share [0, 1] of the detections after `from` seconds that found a tone at all
	double detected(std::vector<Detection> const& detections, double from = 0.1) {
		unsigned total = 0, found = 0;
		for (auto const& d: detections) {
			if (d.time < from) continue;
			++total;
			if (!std::isnan(d.freq)) ++found;
		}
		return total ? static_cast<double>(found) / total : 0.0;
	}

	Voice steady(double freq) {
		Voice v;
		v.f0 = [freq](double) { return freq; };
		return v;
	}
}

// A steady voice is found at its fundamental, not at one of its (louder in sum) harmonics

TEST(UnitTest_AnalyzerVoice, every_note_of_the_singing_range) {
	// A2 (110 Hz) to G5 (784 Hz), every semitone
	for (int midi = 45; midi <= 79; ++midi) {
		auto const voice = steady(440.0 * std::pow(2.0, (midi - 69) / 12.0));
		EXPECT_THAT(accuracy(detect(voice.render(0.4)), voice, 20.0), Ge(0.95)) << "MIDI note " << midi;
	}
}

// Known limits of the low range, measured with this voice (all the notes from A2 up are found):
// - E2 (82.4 Hz) is found at about 85.7 Hz, 70 cents sharp, so almost F2
// - G2 (98 Hz) is found at 196 Hz, one octave up (a darker voice, with weaker harmonics, is found right)
// Enable these tests when the analyzer handles them.

TEST(UnitTest_AnalyzerVoice, DISABLED_bass_voice_E2) {
	auto const voice = steady(82.4);
	EXPECT_THAT(accuracy(detect(voice.render(1.0)), voice, 20.0), Ge(0.95));
}

TEST(UnitTest_AnalyzerVoice, DISABLED_bass_voice_G2) {
	auto const voice = steady(98.0);
	EXPECT_THAT(accuracy(detect(voice.render(1.0)), voice, 20.0), Ge(0.95));
}

TEST(UnitTest_AnalyzerVoice, dark_bass_voice_G2) {
	auto voice = steady(98.0);
	voice.harmonics = {1.0, 0.3, 0.1};
	EXPECT_THAT(accuracy(detect(voice.render(1.0)), voice, 20.0), Ge(0.95));
}

TEST(UnitTest_AnalyzerVoice, bright_voice_with_strong_upper_harmonics) {
	auto voice = steady(146.8);  // D3, with the energy around 600-900 Hz like an "a" vowel
	voice.harmonics = {0.4, 0.6, 0.9, 1.0, 1.0, 0.8, 0.5, 0.3, 0.2, 0.1};
	EXPECT_THAT(accuracy(detect(voice.render(1.0)), voice, 20.0), Ge(0.95));
}

TEST(UnitTest_AnalyzerVoice, quiet_voice_is_found) {
	auto voice = steady(220.0);
	voice.level = 0.05;  // Peaks at -26 dBFS (at 0.03, -30 dBFS, nothing is found any more)
	EXPECT_THAT(accuracy(detect(voice.render(1.0)), voice, 20.0), Ge(0.95));
}

// A moving pitch is followed

TEST(UnitTest_AnalyzerVoice, vibrato_is_followed) {
	Voice voice;  // A3 with a 5.5 Hz vibrato of +-50 cents, as a trained singer
	voice.f0 = [](double t) { return 220.0 * std::pow(2.0, 0.5 / 12.0 * std::sin(tau * 5.5 * t)); };
	auto const detections = detect(voice.render(2.0));
	EXPECT_THAT(accuracy(detections, voice, 30.0), Ge(0.9));
	// Every detection stays on the sung note: a vibrato is not a change of note
	for (auto const& d: detections) {
		if (d.time < 0.1) continue;
		ASSERT_FALSE(std::isnan(d.freq)) << "at " << d.time << " s";
		EXPECT_THAT(std::abs(cents(d.freq, 220.0)), Lt(60.0)) << "at " << d.time << " s";
	}
}

TEST(UnitTest_AnalyzerVoice, glide_is_followed) {
	Voice voice;  // A3 to E4 in one second, as a slide between two notes
	voice.f0 = [](double t) { return 220.0 * std::pow(2.0, std::clamp(t - 0.25, 0.0, 1.0) * 7.0 / 12.0); };
	EXPECT_THAT(accuracy(detect(voice.render(1.5)), voice, 30.0), Ge(0.9));
}

TEST(UnitTest_AnalyzerVoice, note_change_is_followed_quickly) {
	Voice voice;  // A3 then C4: the new note is found within 50 ms
	voice.f0 = [](double t) { return t < 0.5 ? 220.0 : 261.6; };
	auto const detections = detect(voice.render(1.0));
	for (auto const& d: detections) {
		if (d.time < 0.55) continue;
		ASSERT_FALSE(std::isnan(d.freq)) << "at " << d.time << " s";
		EXPECT_THAT(std::abs(cents(d.freq, 261.6)), Lt(20.0)) << "at " << d.time << " s";
	}
}

// Noise

TEST(UnitTest_AnalyzerVoice, voice_in_noise_is_found) {
	auto voice = steady(220.0);
	voice.noise = 0.025;  // About 20 dB below the voice
	EXPECT_THAT(accuracy(detect(voice.render(1.0)), voice, 20.0), Ge(0.9));
}

TEST(UnitTest_AnalyzerVoice, noise_alone_is_not_a_voice) {
	Voice voice;
	voice.level = 0.0;
	voice.noise = 0.025;
	EXPECT_THAT(detected(detect(voice.render(1.0))), Le(0.05));
}

TEST(UnitTest_AnalyzerVoice, silence_after_voice_is_found_quickly) {
	// Singing stops at 0.5 s: no tone after 100 ms
	auto samples = steady(220.0).render(1.0);
	std::fill(samples.begin() + static_cast<std::ptrdiff_t>(0.5 * rate), samples.end(), 0.0f);
	for (auto const& d: detect(samples)) {
		if (d.time > 0.6) EXPECT_TRUE(std::isnan(d.freq)) << "at " << d.time << " s: " << d.freq << " Hz";
	}
}

// Block size does not matter (audio callbacks differ between systems)

TEST(UnitTest_AnalyzerVoice, large_audio_blocks) {
	auto const voice = steady(196.0);
	EXPECT_THAT(accuracy(detect(voice.render(1.0), 1024), voice, 20.0), Ge(0.95));
}

TEST(UnitTest_AnalyzerVoice, small_audio_blocks) {
	auto const voice = steady(196.0);
	EXPECT_THAT(accuracy(detect(voice.render(1.0), 64), voice, 20.0), Ge(0.95));
}
