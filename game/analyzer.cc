#include "analyzer.hh"

#include "util.hh"
#include "libda/fft.hpp"
#include <cmath>
#include <iostream>
#include <iomanip>
#include <stdexcept>

// Phones that are microphones run this same analysis, in data/themes/default/www/js/mic-worklet.js, so that they score
// alike. Change both together: testing/micworklettest.cc compares them.

// Limit the range to avoid noise and useless computation
static const double FFT_MINFREQ = 45.0;
static const double FFT_MAXFREQ = 5000.0;

Analyzer::Analyzer(double rate, std::string id, unsigned step):
  m_step(step),
  m_resampleFactor(1.0),
  m_resamplePos(),
  m_rate(rate),
  m_id(id),
  m_window(FFT_N),
  m_fftLastPhase(FFT_N / 2),
  m_peak(0.0),
  m_oldfreq(0.0)
{
	if (m_step > FFT_N) throw std::logic_error("Analyzer step is larger that FFT_N (ideally it should be less than a fourth of FFT_N).");
	// Hamming window
	for (size_t i=0; i < FFT_N; i++) {
		m_window[i] = static_cast<float>(0.53836 - 0.46164 * std::cos(TAU * static_cast<double>(i) / (FFT_N - 1)));
	}
}

void Analyzer::output(float* begin, float* end, double rate) {
	constexpr unsigned a = 2;
	auto const size = m_passthrough.size();
	auto const out = static_cast<unsigned>((end - begin) / 2) /* stereo */;
	if (out == 0) return;
	const unsigned in = static_cast<unsigned>(m_resampleFactor * (m_rate / rate) * out + 2 * a) /* lanczos kernel */ + 5 /* safety margin for rounding errors */;
	// The resampler below reads pcm[k + j] up to this index: never go past the buffer (large callbacks, e.g. JACK)
	auto const last = static_cast<std::size_t>(m_resamplePos + m_resampleFactor * out) + 2 * a;
	if (last >= static_cast<std::size_t>(m_passthrough.capacity)) return;
	std::vector<float> pcm(m_passthrough.capacity);
	if (!m_passthrough.read(pcm.data(), pcm.data() + in + 4)) return;  // Not enough input yet: don't mix silence nor pop
	for (unsigned i = 0; i < out; ++i) {
		double s = 0.0;
		unsigned k = static_cast<unsigned>(m_resamplePos);
		double x = m_resamplePos - k;
		// Lanczos sampling of input at m_resamplePos
		for (unsigned j = 0; j <= 2 * a; ++j) s += pcm[k + j] * da::lanc<a>(x - j + a);
		s *= 5.0;
		begin[i * 2] = static_cast<float>(begin[i * 2] + s);
		begin[i * 2 + 1] = static_cast<float>(begin[i * 2 + 1] + s);
		m_resamplePos += m_resampleFactor;
	}
	unsigned num = static_cast<unsigned>(m_resamplePos);
	m_resamplePos -= num;
	if (size > 3000) {
		// Reset
		m_passthrough.pop(m_passthrough.size() - 700);
		m_resampleFactor = 1.0;
	} else {
		m_passthrough.pop(num);
		m_resampleFactor = 0.99 * m_resampleFactor + 0.01 * (size > 700 ? 1.02 : 0.98);
	}
}


namespace {
	struct Peak {
		double freq;
		double db;
		bool harm[Tone::MAXHARM];
		Peak(double _freq = 0.0, double _db = -getInf()):
		  freq(_freq), db(_db)
		{
			for (auto& h: harm) h = false;
		}
		void clear() {
			freq = 0.0;
			db = -getInf();
		}
	};

	Peak& match(std::vector<Peak>& peaks, std::size_t pos) {
		std::size_t best = pos;
		if (peaks[pos - 1].db > peaks[best].db) best = pos - 1;
		if (peaks[pos + 1].db > peaks[best].db) best = pos + 1;
		return peaks[best];
	}
}

bool Analyzer::calcFFT() {
	float pcm[FFT_N];
	// Read FFT_N samples, move forward by m_step samples
	if (!m_buf.read(pcm, pcm + FFT_N)) return false;
	m_buf.pop(m_step);
	// Peak level calculation of the most recent m_step samples (the rest is overlap)
	for (float const* ptr = pcm + FFT_N - m_step; ptr != pcm + FFT_N; ++ptr) {
		float s = *ptr;
		float p = s * s;
		if (p > m_peak) m_peak = p; else m_peak *= 0.999;
	}
	// Calculate FFT
	m_fft = da::fft<FFT_P>(pcm, m_window);
	return true;
}

void Analyzer::calcTones() {
	// Precalculated constants
	const double freqPerBin = m_rate / FFT_N;
	const double stepRate = m_rate / m_step;  // Steps per second
	const double phaseStep = double(m_step) / FFT_N;
	const double normCoeff = 1.0 / FFT_N;
	const double minMagnitude = pow(10, -80.0 / 20.0) / normCoeff; // -80 dB
	// Limit frequency range of processing
	const size_t kMin = std::max(size_t(1), size_t(FFT_MINFREQ / freqPerBin));
	const size_t kMax = std::min(FFT_N / 2, size_t(FFT_MAXFREQ / freqPerBin));
	std::vector<Peak> peaks(kMax + 1); // One extra to simplify loops
	for (size_t k = 1; k <= kMax; ++k) {
		double magnitude = std::abs(m_fft[k]);
		double phase = std::arg(m_fft[k]) / TAU;
		double delta = phase - m_fftLastPhase[k];
		m_fftLastPhase[k] = static_cast<float>(phase);
		// Use phase difference over a step to calculate what the frequency must be
		double freq = stepRate * (std::round(static_cast<double>(k) * phaseStep - delta) + delta);
		if (freq > 1.0 && magnitude > minMagnitude) {
			peaks[k].freq = freq;
			peaks[k].db = 20.0 * log10(normCoeff * magnitude);
		}
	}
	// Prefilter peaks
	double prevdb = peaks[0].db;
	for (size_t k = 1; k < kMax; ++k) {
		double db = peaks[k].db;
		if (db > prevdb) peaks[k - 1].clear();
		if (db < prevdb) peaks[k].clear();
		prevdb = db;
	}
	// Find the tones (collections of harmonics) from the array of peaks
	tones_t tones;
	for (size_t k = kMax - 1; k >= kMin; --k) {
		if (peaks[k].db < -60.0) continue;
		// Find the best divider for getting the fundamental from peaks[k]
		std::size_t bestDiv = 1;
		int bestScore = 0;
		for (std::size_t div = 2; div <= Tone::MAXHARM && k / div > 1; ++div) {
			double freq = peaks[k].freq / static_cast<double>(div); // Fundamental
			int score = 0;
			for (std::size_t n = 1; n < div && n < 8; ++n) {
				Peak& p = match(peaks, k * n / div);
				--score;
				if (p.db < -80.0 || std::abs(p.freq / static_cast<double>(n) / freq - 1.0) > .03) continue;
				if (n == 1) score += 4; // Extra for fundamental
				score += 2;
			}
			if (score > bestScore) {
				bestScore = score;
				bestDiv = div;
			}
		}
		// Construct a Tone by combining the fundamental frequency (freq) and all harmonics
		Tone t;
		std::size_t count = 0;
		double freq = peaks[k].freq / static_cast<double>(bestDiv);
		t.db = peaks[k].db;
		for (std::size_t n = 1; n <= bestDiv; ++n) {
			// Find the peak for n'th harmonic
			Peak& p = match(peaks, k * n / bestDiv);
			if (std::abs(p.freq / static_cast<double>(n) / freq - 1.0) > .03) continue; // Does it match the fundamental freq?
			if (p.db > t.db - 10.0) {
				t.db = std::max(t.db, p.db);
				++count;
				t.freq += p.freq / static_cast<double>(n);
			}
			t.harmonics[n - 1] = p.db;
			p.clear();
		}
		t.freq /= static_cast<double>(count);
		// If the tone seems strong enough, add it (-3 dB compensation for each harmonic)
		if (t.db > -40.0 - 3.0 * static_cast<double>(count)) {
			t.stabledb = t.db;
			tones.push_back(t);
		}
	}
	mergeWithOld(tones);
	m_tones.swap(tones);
}

void Analyzer::mergeWithOld(tones_t& tones) const {
	tones.sort();
	auto it = tones.begin();
	// Iterate over old tones
	for (auto const& old: m_tones) {
		// Try to find a matching new tone
		while (it != tones.end() && *it < old) ++it;
		// If match found
		if (it != tones.end() && *it == old) {
			// Merge the old tone into the new tone
			it->age = old.age + 1;
			it->stabledb = 0.8 * old.stabledb + 0.2 * it->db;
			it->freq = 0.5 * old.freq + 0.5 * it->freq;
		} else if (old.db > -70.0) {
			// Insert a decayed version of the old tone into new tones
			Tone& t = *tones.insert(it, old);
			t.db -= 5.0;
			t.stabledb -= 0.1;
		}
	}
}

void Analyzer::process() {
	if (m_remote) return processRemote();
	// Try calculating FFT and calculate tones until no more data in input buffer
	while (calcFFT()) calcTones();
}

void Analyzer::processRemote() {
	tones_t tones;
	m_peak = 0.0;
	auto const remote = m_remote();
	if (remote && remote->freq > 0.0) {
		Tone t;
		t.freq = remote->freq;
		t.db = remote->db;
		t.stabledb = remote->db;
		t.age = Tone::MINAGE;  // The remote analysis only reports tones it has already found stable
		tones.push_back(t);
		m_peak = std::pow(10.0, remote->db / 10.0);
	}
	m_tones.swap(tones);
}

Tone const* Analyzer::findTone(double minfreq, double maxfreq) const {
	if (m_tones.empty()) {
		m_oldfreq = 0.0;
		return nullptr;
	}
	double db = std::max_element(m_tones.begin(), m_tones.end(), Tone::dbCompare)->db;
	Tone const* best = nullptr;
	double bestscore = 0;
	for (tones_t::const_iterator it = m_tones.begin(); it != m_tones.end(); ++it) {
		if (it->db < db - 20.0 || it->freq < minfreq || it->age < Tone::MINAGE)
			continue;
		if (it->freq > maxfreq)
			break;
		double score = it->db - std::max(180.0, std::abs(it->freq - 300.0)) / 10.0;
		if (m_oldfreq != 0.0 && std::fabs(it->freq/m_oldfreq - 1.0) < 0.05)
			score += 10.0;
		if (best && bestscore > score)
			break;
		best = &*it;
		bestscore = score;
	}
	m_oldfreq = (best ? best->freq : 0.0);
	return best;
}
