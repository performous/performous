#include "previewbeats.hh"

#include <utility>

Song::Beats detectPreviewBeats(aubio_tempo_t& tempo, fvec_t const& samples, unsigned hopSize, double previewStart) {
	Song::Beats beats;
	if (hopSize == 0) return beats;
	std::unique_ptr<fvec_t, void(*)(fvec_t*)> found(new_fvec(1), [](fvec_t* p) { del_fvec(p); });
	double firstBeat = 0.0, firstPeriod = 0.0;
	for (uint_t pos = 0; pos + hopSize <= samples.length; pos += hopSize) {
		fvec_t hop{hopSize, samples.data + pos};  // A view on the samples: aubio only reads them
		aubio_tempo_do(&tempo, &hop, found.get());
		if (found->data[0] == 0) continue;
		double const beat = aubio_tempo_get_last_s(&tempo);
		if (beats.empty()) {  // Time and period of the first beat found
			firstBeat = beat;
			firstPeriod = aubio_tempo_get_period_s(&tempo);
		}
		beats.push_back(beat + previewStart);
	}
	if (beats.empty() || firstPeriod <= 0.0) return beats;
	Song::Beats earlier;
	for (double beat = firstBeat - firstPeriod; beat > 0.02; beat -= firstPeriod) earlier.push_back(beat + previewStart);
	beats.insert(beats.begin(), earlier.rbegin(), earlier.rend());
	return beats;
}

void PreviewBeats::set(Song::MusicFiles const& music, Song::Beats beats) {
	auto shared = std::make_shared<Song::Beats const>(std::move(beats));
	std::lock_guard<std::mutex> l(m_mutex);
	m_music = music;
	m_beats = std::move(shared);
}

std::shared_ptr<Song::Beats const> PreviewBeats::get(Song::MusicFiles const& music) const {
	std::lock_guard<std::mutex> l(m_mutex);
	if (!m_beats || m_music != music) return nullptr;
	return m_beats;
}
