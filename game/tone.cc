#include "tone.hh"

#include "util.hh"

#include <cmath>

Tone::Tone():
  db(-getInf()), stabledb(-getInf()) {
	for (auto& h: harmonics) h = -getInf();
}

bool Tone::operator==(double f) const {
	return std::abs(freq / f - 1.0) < 0.05;
}


