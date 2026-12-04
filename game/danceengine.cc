#include "danceengine.hh"

#include <algorithm>

namespace {
	int getNextBigStreak(int prev) { return prev + 10; }

	struct lessEnd {
		bool operator()(const DanceNote& left, const DanceNote& right) {
			return left.note.end < right.note.end;
		}
	};
}

double DanceEngine::points(double error) {
	double ac = accuracy(error);
	if (ac > 0.90) return 50.0;  // Perfect
	if (ac > 0.80) return 40.0;  // Excellent
	if (ac > 0.70) return 30.0;  // Great
	if (ac > 0.60) return 20.0;  // Good
	if (ac > 0.40) return 15.0;  // OK
	if (ac > 0.20) return 10.0;  // Late/Early
	return 5.0;  // Way off
}

DanceEngine::DanceEngine(Listener& listener, Stops const& stops): m_listener(listener), m_stops(stops) {
	std::fill(m_pressed, m_pressed + max_panels, false);
	setNotes(Notes());
}

void DanceEngine::setNotes(Notes const& notes) {
	m_notes.clear();
	for (auto const& n: notes) m_notes.push_back(DanceNote(n));
	std::sort(m_notes.begin(), m_notes.end(), lessEnd()); // for engine's iterators
	m_notesIt = m_notes.begin();
	for (auto& noteIt: m_activeNotes) noteIt = m_notes.end();
	m_scoreFactor = 1;
	if (!m_notes.empty()) m_scoreFactor = 10000.0 / (50 * static_cast<double>(m_notes.size())); // maxpoints / (notepoint * notes)
}

void DanceEngine::resetScore() {
	m_score = 0;
	m_streak = 0;
	m_longestStreak = 0;
	m_bigStreak = 0;
}

double DanceEngine::beginFrame(double time) {
	// Handle stops
	bool outsideStop = true;
	for (auto const& stop: m_stops) {
		if (stop.first >= time) break;
		if (time < stop.first + stop.second) {  // Inside stop
			time = stop.first;
			if (!m_insideStop) {
				m_listener.onStop();
				m_insideStop = true;
			}
			outsideStop = false;
			break;
		}
		time -= stop.second;
	}
	if (outsideStop && m_insideStop) m_insideStop = false;
	// Before the presses of this frame, so that they are checked against the notes still in their window
	passNotes(time);
	return time;
}

void DanceEngine::input(double time, unsigned panel, bool pressed) {
	m_pressed[panel] = pressed;
	// Handle release events
	if (!pressed) {
		auto it = m_activeNotes[panel];
		if(it != m_notes.end()) {
			if(!it->releaseTime && it->note.end > time + maxTolerance) {
				it->releaseTime = time;
				it->score = 0;
				m_streak = 0;
			}
		}
		return;
	}

	// So it was a PRESS event: it hits the closest note of this panel in the window. The notes are sorted
	// by their end, so a hold that begins close to the press may come after a farther tap.
	auto hit = m_notes.end();
	for (auto it = m_notesIt; it != m_notes.end() && time <= it->note.end + maxTolerance; ++it) {
		if (it->isHit || panel != static_cast<unsigned>(it->note.note)) continue;
		double const error = std::abs(time - it->note.begin);
		if (error <= maxTolerance && (hit == m_notes.end() || error < std::abs(time - hit->note.begin))) hit = it;
	}
	if (hit == m_notes.end()) return;
	hit->isHit = true;
	if (hit->note.type != Note::Type::MINE) {
		hit->score = static_cast<int>(points(hit->note.begin - time));
		hit->error = hit->note.begin - time;
		m_streak++;
		if (m_streak > m_longestStreak) m_longestStreak = m_streak;
	} else { // Mine!
		if (settings.missPenalty) {
			m_score -= points(0);
		}
		m_streak = 0;
	}
	m_activeNotes[panel] = hit;
}

void DanceEngine::passNotes(double time) {
	for (DanceNotes::iterator& it = m_notesIt; it != m_notes.end() && time > it->note.end + maxTolerance; it++) {
		if(!it->isHit) { // Missed
			if (it->note.type != Note::Type::MINE) m_streak = 0;
		} else { // Hit, add score
			if(it->note.type != Note::Type::MINE) m_score += it->score;
			if(!it->releaseTime) it->releaseTime = time;
		}
		m_listener.onNotePassed(time);
	}
}

void DanceEngine::update(double time) {
	// Holding button when mine comes?
	for (auto it = m_notesIt; it != m_notes.end() && time <= it->note.begin + maxTolerance; ++it) {
		if(!it->isHit && it->note.type == Note::Type::MINE && m_pressed[static_cast<unsigned>(it->note.note)] &&
		  it->note.begin >= time - maxTolerance && it->note.end <= time + maxTolerance) {
			it->isHit = true;
			if (settings.missPenalty) {
				m_score -= points(0);
			}
		}
	}

	// Check if a long streak goal has been reached
	if (m_streak >= getNextBigStreak(m_bigStreak)) {
		m_bigStreak = getNextBigStreak(m_bigStreak);
		m_listener.onBigStreak(m_bigStreak);
	}
}
