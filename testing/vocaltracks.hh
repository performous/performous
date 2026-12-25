#pragma once

// Vocal tracks made up for the tests of the singing engine

#include "game/notes.hh"

#include <cmath>
#include <initializer_list>

namespace vocaltracks {

struct Sung { double begin, end; double midi; Note::Type type = Note::Type::NORMAL; };

inline Note makeNote(double begin, double end, double midi, Note::Type type) {
	Note n;
	n.begin = begin;
	n.end = end;
	n.note = n.notePrev = static_cast<float>(midi);
	n.type = type;
	return n;
}

/// A vocal track as the song parsers leave it: notes, lines separated by SLEEP notes, score factor, times
inline VocalTrack makeTrack(std::initializer_list<Sung> notes) {
	VocalTrack track("test");
	for (auto const& n: notes) track.notes.push_back(makeNote(n.begin, n.end, n.midi, n.type));
	double maxScore = 0.0;
	for (auto const& n: track.notes) maxScore += n.maxScore();
	track.m_scoreFactor = 1.0 / maxScore;
	track.beginTime = track.notes.front().begin;
	track.endTime = track.notes.back().end;
	return track;
}

inline Sung sleep(double begin, double end) { return {begin, end, 0.0, Note::Type::SLEEP}; }

inline double freq(double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); }

}
