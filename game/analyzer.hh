#pragma once

#include "ringbuffer.hh"
#include "tone.hh"

#include <cstdint>
#include <complex>
#include <functional>
#include <optional>
#include <vector>
#include <list>
#include <algorithm>
#include <cmath>

static const unsigned FFT_P = 10;
static const std::size_t FFT_N = 1 << FFT_P;

 /** class to analyze input audio and transform it to frequency domain to get tone data */
class Analyzer {
  public:
	Analyzer(const Analyzer&) = delete;
	const Analyzer& operator=(const Analyzer&) = delete;
	/// fast fourier transform vector
	using fft_t = std::vector<std::complex<float>>;
	/// list of tones
	using tones_t = std::list<Tone>;
	/// constructor
	Analyzer(double rate, std::string id, unsigned step = 200);
	/** Add input data to buffer. This is thread-safe (against other functions). **/
	template <typename InIt> void input(InIt begin, InIt end) {
		m_buf.insert(begin, end);
		m_passthrough.insert(begin, end);
	}
	/** Call this to process all data input so far. **/
	void process();
	/** Get the raw FFT. **/
	fft_t const& getFFT() const { return m_fft; }
	/** Get the peak level in dB (negative value, 0.0 = clipping). **/
	double getPeak() const { return 10.0 * log10(m_peak); }
	/** Get a list of all tones detected. **/
	tones_t const& getTones() const { return m_tones; }
	/** Find a tone within the singing range; prefers strong tones around 200-400 Hz. **/
	Tone const* findTone(double minfreq = 65.0, double maxfreq = 1000.0) const;
	/** Give data away for mic pass-through */
	void output(float* begin, float* end, double rate);
	/** Returns the id (color name) of the mic */
	std::string const& getId() const { return m_id; }
	/** Changes the id. Main thread only, like reading it. A Player keeps the color it started the song with. **/
	void setId(std::string id) { m_id = std::move(id); }
	/** A tone found elsewhere, e.g. by a network microphone that analyses its own audio. **/
	struct RemoteTone {
		double freq = 0.0;  ///< Hz; 0 = no tone
		double db = -200.0;  ///< Stable level, dB
	};
	/** Gives the current tone, or nothing during silence. Called by process(), from whichever thread calls that. **/
	using RemoteSource = std::function<std::optional<RemoteTone>()>;
	/** Makes process() report the source's tone instead of analysing input. **/
	void setRemoteSource(RemoteSource source) { m_remote = std::move(source); }
	bool isRemote() const { return static_cast<bool>(m_remote); }

  private:
	bool calcFFT();
	void calcTones();
	void mergeWithOld(tones_t& tones) const;
	void processRemote();

	const unsigned m_step;
	RingBuffer<2 * FFT_N> m_buf;  // Twice the FFT size should give enough room for sliding window and for engine delays
	RingBuffer<4096> m_passthrough;
	double m_resampleFactor;
	double m_resamplePos;
	double m_rate;
	std::string m_id;
	std::vector<float> m_window;
	fft_t m_fft;
	std::vector<float> m_fftLastPhase;
	double m_peak;
	tones_t m_tones;
	mutable double m_oldfreq;
	RemoteSource m_remote;
};
