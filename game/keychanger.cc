#include "keychanger.hh"

#include <algorithm>
#include <cmath>

namespace {
	constexpr double PI = 3.14159265358979323846;
}

KeyChanger::KeyChanger(): m_ring(2 * RING), m_window(HOP), m_continuation(MAX_POINTS), m_candidates(MAX_POINTS + SEARCH_STEPS) {
	for (std::size_t i = 0; i < HOP; ++i)
		m_window[i] = static_cast<float>(0.5 - 0.5 * std::cos(PI * (static_cast<double>(i) + 0.5) / static_cast<double>(HOP)));
}

void KeyChanger::setKey(int semitones) {
	semitones = std::clamp(semitones, -MAX_KEY, MAX_KEY);
	if (semitones == m_key) return;
	m_key = semitones;
	if (m_key == 0) return;
	m_ratio = std::pow(2.0, m_key / 12.0);
	makeFilter();
}

void KeyChanger::reset() {
	std::fill(m_ring.begin(), m_ring.end(), 0.0f);
	m_fed = 0;
	m_fade = 0;
}

void KeyChanger::feed(float const* ahead, std::size_t frames) {
	for (std::size_t i = 0; i < frames; ++i, ++m_fed) {
		std::size_t const pos = 2 * (static_cast<std::size_t>(m_fed) & (RING - 1));
		m_ring[pos] = ahead[2 * i];
		m_ring[pos + 1] = ahead[2 * i + 1];
	}
}

void KeyChanger::process(float const* ahead, float const* now, float* out, std::size_t frames) {
	while (frames > 0) {
		std::size_t const count = std::min(frames, CHUNK);
		std::int64_t const time = m_fed - static_cast<std::int64_t>(LATENCY);
		feed(ahead, count);
		if (m_key == 0 && m_fade == 0) {
			std::copy(now, now + 2 * count, out);
		} else {
			if (m_fade == 0) {
				// Begin with the slice of one hop ago, so that this one has something to continue
				startSlice(time - static_cast<std::int64_t>(HOP), false);
				m_slicePos = HOP;
			}
			for (std::size_t i = 0; i < count; ++i) {
				if (m_slicePos == HOP) {
					startSlice(time + static_cast<std::int64_t>(i), true);
					m_slicePos = 0;
				}
				auto const pos = static_cast<double>(m_slicePos);
				Frame const begin = read(m_slice.source + m_slice.ratio * pos);
				Frame const end = read(m_previous.source + m_previous.ratio * (static_cast<double>(HOP) + pos));
				float const window = m_window[m_slicePos];
				if (m_key != 0) m_fade = std::min(m_fade + 1, FADE);
				else if (m_fade > 0) --m_fade;
				float const changed = static_cast<float>(m_fade) / static_cast<float>(FADE);
				for (std::size_t ch = 0; ch < 2; ++ch)
					out[2 * i + ch] = changed * (window * begin[ch] + (1.0f - window) * end[ch]) + (1.0f - changed) * now[2 * i + ch];
				++m_slicePos;
			}
		}
		ahead += 2 * count;
		now += 2 * count;
		out += 2 * count;
		frames -= count;
	}
}

float KeyChanger::mono(std::int64_t frame) const {
	std::size_t const pos = 2 * (static_cast<std::size_t>(frame) & (RING - 1));
	return m_ring[pos] + m_ring[pos + 1];
}

/// Windowed sinc for reading between frames; when playing faster it also removes what would exceed the sample rate
void KeyChanger::makeFilter() {
	double const cutoff = std::min(1.0, 1.0 / m_ratio);
	double const half = static_cast<double>(TAPS) / 2.0;
	for (std::size_t phase = 0; phase <= PHASES; ++phase) {
		double sum = 0.0;
		std::array<double, TAPS> taps{};
		for (std::size_t tap = 0; tap < TAPS; ++tap) {
			double const x = static_cast<double>(tap) - (half - 1.0) - static_cast<double>(phase) / static_cast<double>(PHASES);
			double const sinc = std::abs(x) < 1e-9 ? cutoff : std::sin(PI * cutoff * x) / (PI * x);
			taps[tap] = sinc * (0.5 + 0.5 * std::cos(PI * std::min(1.0, std::abs(x) / half)));
			sum += taps[tap];
		}
		for (std::size_t tap = 0; tap < TAPS; ++tap) m_filter[phase][tap] = static_cast<float>(taps[tap] / sum);
	}
}

/// The music at a position between frames
KeyChanger::Frame KeyChanger::read(double pos) const {
	double const whole = std::floor(pos);
	double const phase = (pos - whole) * static_cast<double>(PHASES);
	std::size_t const index = std::min(static_cast<std::size_t>(phase), PHASES - 1);
	float const between = static_cast<float>(phase - static_cast<double>(index));
	std::int64_t const first = static_cast<std::int64_t>(whole) - static_cast<std::int64_t>(TAPS / 2 - 1);
	float left = 0.0f, right = 0.0f;
	for (std::size_t tap = 0; tap < TAPS; ++tap) {
		float const a = m_filter[index][tap];
		float const gain = a + between * (m_filter[index + 1][tap] - a);
		std::size_t const at = 2 * (static_cast<std::size_t>(first + static_cast<std::int64_t>(tap)) & (RING - 1));
		left += gain * m_ring[at];
		right += gain * m_ring[at + 1];
	}
	return {left, right};
}

/// Begin a slice at the given time; the previous one fades out during its first half
void KeyChanger::startSlice(std::int64_t time, bool align) {
	// The middle of the slice is at its own time in the song
	double const nominal = static_cast<double>(time) + static_cast<double>(HOP) * (1.0 - m_ratio);
	m_previous = m_slice;
	m_slice.ratio = m_ratio;
	m_slice.source = align ? findSource(m_previous.source + m_previous.ratio * static_cast<double>(HOP), nominal) : nominal;
}

/// Where near its nominal place a slice sounds most like the continuation of the previous one (target)
double KeyChanger::findSource(double target, double nominal) {
	std::int64_t const a = static_cast<std::int64_t>(std::floor(target));
	std::int64_t const b = static_cast<std::int64_t>(std::floor(nominal));
	std::size_t const points = std::min(MAX_POINTS, static_cast<std::size_t>(static_cast<double>(HOP) * m_ratio) / COARSE);
	// Of equally good places, prefer the nearest
	auto rate = [](float product, float energy, int offset) {
		if (energy <= 1e-9f) return 0.0f;
		return product / std::sqrt(energy) * (1.0f - 0.05f * static_cast<float>(std::abs(offset)) / static_cast<float>(SEARCH));
	};
	// Rough search, in steps of COARSE frames averaged together
	auto average = [this](std::int64_t from, std::size_t point) {
		float sum = 0.0f;
		for (std::size_t k = 0; k < COARSE; ++k) sum += mono(from + static_cast<std::int64_t>(point * COARSE + k));
		return sum;
	};
	for (std::size_t i = 0; i < points; ++i) m_continuation[i] = average(a, i);
	for (std::size_t i = 0; i < points + SEARCH_STEPS; ++i) m_candidates[i] = average(b - SEARCH, i);
	int rough = 0;
	float bestValue = 0.0f;
	for (std::size_t step = 0; step <= SEARCH_STEPS; ++step) {
		float product = 0.0f, energy = 0.0f;
		float const* candidate = m_candidates.data() + step;
		for (std::size_t i = 0; i < points; ++i) {
			product += m_continuation[i] * candidate[i];
			energy += candidate[i] * candidate[i];
		}
		int const offset = static_cast<int>(step * COARSE) - SEARCH;
		float const value = rate(product, energy, offset);
		if (value > bestValue) { bestValue = value; rough = offset; }
	}
	if (bestValue <= 0.0f) return nominal;  // Silence, or nothing similar
	// Fine search around it, frame by frame
	constexpr int NEAR = static_cast<int>(COARSE);
	std::array<float, 2 * COARSE + 1> values{};
	std::size_t best = 0;
	for (std::size_t n = 0; n < values.size(); ++n) {
		int const offset = rough - NEAR + static_cast<int>(n);
		float product = 0.0f, energy = 0.0f;
		for (std::size_t i = 0; i < points; ++i) {
			auto const at = static_cast<std::int64_t>(i * COARSE);
			float const y = mono(b + offset + at);
			product += mono(a + at) * y;
			energy += y * y;
		}
		values[n] = rate(product, energy, offset);
		if (values[n] > values[best]) best = n;
	}
	// Between frames: the top of the parabola through the best value and its neighbours. Errors would add up in high tones.
	double between = 0.0;
	if (best > 0 && best + 1 < values.size()) {
		double const before = values[best - 1], after = values[best + 1], curve = before - 2.0 * values[best] + after;
		if (curve < 0.0) between = 0.5 * (before - after) / curve;
	}
	return static_cast<double>(b + rough - NEAR) + static_cast<double>(best) + between + (target - static_cast<double>(a));
}
