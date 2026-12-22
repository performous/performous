#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

/// Changes the key of stereo music while it plays, without changing its tempo.
///
/// Overlapping slices of the music are played faster or slower, which changes their pitch. Each slice starts where
/// its waveform best continues the previous one (WSOLA, as in FFmpeg's atempo filter), close to its place in the song.
///
/// That needs the music a little ahead of what is heard: feed it LATENCY frames early, and pass the same music at its
/// normal time as well. In the original key the latter is played untouched.
class KeyChanger {
  public:
	static constexpr int MAX_KEY = 5; ///< Semitones up or down
	static constexpr std::size_t LATENCY = 5120; ///< How many frames early the music must be fed

	KeyChanger();
	/// Set the key in semitones from the original, limited to +-MAX_KEY
	void setKey(int semitones);
	int key() const { return m_key; }
	/// Forget the music fed so far (after a jump in the song); the key stays
	void reset();
	/// Feed music without playing any: the first LATENCY frames after a reset
	void feed(float const* ahead, std::size_t frames);
	/// Play some frames. All buffers are interleaved stereo; `ahead` is the music LATENCY frames after `now`.
	void process(float const* ahead, float const* now, float* out, std::size_t frames);

  private:
	static constexpr std::size_t HOP = 1920; ///< Frames from slice to slice; each slice is two hops long
	static constexpr int SEARCH = 576; ///< How far a slice may move from its place to fit the previous one, in frames
	static constexpr std::size_t RING = 16384; ///< Frames of music kept, a power of two
	static constexpr std::size_t CHUNK = 1024; ///< Frames handled at once, so that the ring always holds enough
	static constexpr std::size_t FADE = 960; ///< Frames to fade between the original and the changed key
	static constexpr std::size_t TAPS = 16, PHASES = 128; ///< Interpolation filter

	static constexpr std::size_t COARSE = 4; ///< Step of the rough search for the best place, in frames
	static constexpr std::size_t SEARCH_STEPS = 2 * SEARCH / COARSE;
	static constexpr std::size_t MAX_POINTS = 2 * HOP / COARSE;

	using Frame = std::array<float, 2>;
	struct Slice {
		double source = 0.0; ///< Where in the music it begins
		double ratio = 1.0; ///< Speed at which it is played
	};

	float mono(std::int64_t frame) const;
	Frame read(double pos) const;
	void makeFilter();
	void startSlice(std::int64_t time, bool align);
	double findSource(double target, double nominal);

	int m_key = 0;
	double m_ratio = 1.0; ///< Speed at which new slices are played; keeps its value while fading back to the original key
	std::vector<float> m_ring;
	std::int64_t m_fed = 0; ///< Frames fed since the reset
	Slice m_slice, m_previous; ///< The slice fading in and the one fading out
	std::size_t m_slicePos = HOP; ///< Frames played of the slice fading in
	std::size_t m_fade = 0; ///< 0 = original key, FADE = changed key
	std::vector<float> m_window; ///< Fade-in of a slice
	std::vector<float> m_continuation, m_candidates; ///< Averaged music for the rough search
	std::array<std::array<float, TAPS>, PHASES + 1> m_filter{};
};
