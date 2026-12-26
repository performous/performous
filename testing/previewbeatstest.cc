#include "common.hh"

#include "game/previewbeats.hh"

#include <cmath>
#include <memory>

namespace {
	unsigned const rate = 48000, win = 1536, hop = 768;  // As in Audio

	using Tempo = std::unique_ptr<aubio_tempo_t, void(*)(aubio_tempo_t*)>;
	Tempo newTempo() { return Tempo(new_aubio_tempo("default", win, hop, rate), [](aubio_tempo_t* p) { del_aubio_tempo(p); }); }

	using Samples = std::unique_ptr<fvec_t, void(*)(fvec_t*)>;
	/// Drum hits every period seconds, the first one at first seconds
	Samples clicks(double seconds, double first, double period) {
		Samples samples(new_fvec(static_cast<uint_t>(seconds * rate)), [](fvec_t* p) { del_fvec(p); });
		for (double t = first; t < seconds; t += period) {
			auto const start = static_cast<uint_t>(t * rate);
			for (uint_t i = 0; i < 4800 && start + i < samples->length; ++i) {  // A drum hit: 100 ms of a decaying low tone
				auto const x = static_cast<float>(i);
				samples->data[start + i] = 0.8f * std::exp(-x / 800.0f) * std::sin(0.02f * x);
			}
		}
		return samples;
	}
}

TEST(PreviewBeats, FollowsTheMusicFromThePreviewStart) {
	auto const samples = clicks(12.0, 0.25, 0.5);  // 120 BPM
	auto const tempo = newTempo();
	auto const beats = detectPreviewBeats(*tempo, *samples, hop, 30.0);
	// aubio may miss some hits: each beat found is on a hit, in order, and none is found twice
	ASSERT_GE(beats.size(), 8u);
	EXPECT_GE(beats.front(), 30.0);
	EXPECT_LT(beats.front(), 30.6);  // Beats before the first one found are added back to the start
	EXPECT_LT(beats.back(), 42.0);
	for (std::size_t i = 0; i + 1 < beats.size(); ++i) {
		double const hits = (beats[i + 1] - beats[i]) / 0.5;
		EXPECT_GE(hits, 0.9) << beats[i];
		EXPECT_NEAR(hits, std::round(hits), 0.1) << beats[i];
	}
}

TEST(PreviewBeats, SilenceHasNoBeats) {
	auto const samples = clicks(5.0, 10.0, 1.0);
	auto const tempo = newTempo();
	EXPECT_TRUE(detectPreviewBeats(*tempo, *samples, hop, 30.0).empty());
}

TEST(PreviewBeats, KeepsOnlyTheBeatsOfTheLastMusic) {
	// The audio thread found the beats again each time it prepared a preview, and added them to the song's:
	// coming back to a song, or waiting for one of its tracks, doubled them out of order.
	Song::MusicFiles const song{{"background", "song.ogg"}}, other{{"background", "other.ogg"}};
	PreviewBeats preview;
	EXPECT_EQ(preview.get(song), nullptr);
	preview.set(song, {1.0, 2.0});
	preview.set(song, {1.0, 2.0});
	ASSERT_NE(preview.get(song), nullptr);
	EXPECT_EQ(*preview.get(song), (Song::Beats{1.0, 2.0}));
	EXPECT_EQ(preview.get(other), nullptr);  // The screen moved on to another song
	auto const drawn = preview.get(song);
	preview.set(other, {3.0});
	EXPECT_EQ(*drawn, (Song::Beats{1.0, 2.0}));  // What the screen draws with stays valid
	EXPECT_EQ(preview.get(song), nullptr);
	EXPECT_EQ(*preview.get(other), (Song::Beats{3.0}));
}
