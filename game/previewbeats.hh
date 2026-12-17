#pragma once

#include "song.hh"

#include "aubio/aubio.h"

#include <memory>
#include <mutex>

/// Finds the beats of a song preview, to make the song screen pulse with its music.
/// samples are the preview's mono samples, from previewStart seconds into the song; the times returned are in the song.
/// The tempo detector should be new for this song. Before the first beat found, beats are added at the period found
/// there, back to the start of the preview.
Song::Beats detectPreviewBeats(aubio_tempo_t& tempo, fvec_t const& samples, unsigned hopSize, double previewStart);

/// The beats of the preview that plays: the audio thread finds them, the song screen draws with them.
class PreviewBeats {
public:
	/// Replaces the beats with those of this music
	void set(Song::MusicFiles const& music, Song::Beats beats);
	/// The beats of this music, or null if its preview has none
	std::shared_ptr<Song::Beats const> get(Song::MusicFiles const& music) const;
private:
	mutable std::mutex m_mutex;
	Song::MusicFiles m_music;
	std::shared_ptr<Song::Beats const> m_beats;
};
