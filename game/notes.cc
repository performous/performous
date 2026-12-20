#include "notes.hh"

#include "configuration.hh"
#include "util.hh"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

NoteStars& NoteStars::operator=(NoteStars const& other) {
	if (this == &other) return *this;
	std::size_t count = other.size();
	for (std::size_t i = 0; i < count; ++i) m_colors[i] = other.m_colors[i];
	m_count.store(count, std::memory_order_release);
	return *this;
}

bool NoteStars::add(Color const& color) {
	std::size_t count = m_count.load(std::memory_order_relaxed); // Only this thread changes it
	if (count == CAPACITY) return false;
	m_colors[count] = color; // Written before the count makes it visible to readers
	m_count.store(count + 1, std::memory_order_release);
	return true;
}

Note::Note(): begin(getNaN()), end(getNaN()), phase(getNaN()), power(static_cast<float>(getNaN())), type(Note::Type::NORMAL), note(), notePrev() {}

double Note::diff(double note, double n) { return remainder(n - note, 12.0); }
double Note::maxScore() const { return scoreMultiplier() * (end - begin); }

double Note::clampDuration(double b, double e) const {
	double len = std::min(e, end) - std::max(b, begin);
	return len > 0.0 ? len : 0.0;
}

double Note::score(double n, double b, double e) const {
	return score(n, b, e, thresholdForFullScore(), thresholdForNonzeroScore());
}

double Note::score(double n, double b, double e, double thresholdFull, double thresholdNonzero) const {
	return scoreMultiplier() * powerFactor(n, thresholdFull, thresholdNonzero) * clampDuration(b, e);
}

double Note::scoreMultiplier() const {
	switch(type) {
		case Note::Type::GOLDEN:
		case Note::Type::GOLDENRAP:
			return 2.0;
		case Note::Type::SLEEP:
			return 0.0;
		case Note::Type::FREESTYLE:
		case Note::Type::RAP:
		case Note::Type::NORMAL:
		case Note::Type::SLIDE:
		case Note::Type::TAP:
		case Note::Type::HOLDBEGIN:
		case Note::Type::HOLDEND:
		case Note::Type::ROLL:
		case Note::Type::MINE:
		case Note::Type::LIFT:
			return 1.0;
	}
	return 0.0;
}

double thresholdForFullScore() {
	switch(GameDifficulty(config["game/difficulty"].ui())){
		case GameDifficulty::PERFECT:
			return 0.2151;
		case GameDifficulty::HARD:
			return 0.5;
		case GameDifficulty::NORMAL:
		default:
			return 0.5;
	}
}

double thresholdForNonzeroScore() {
	switch(GameDifficulty(config["game/difficulty"].ui())){
		case GameDifficulty::PERFECT:
			return 0.5;
		case GameDifficulty::HARD:
			return 1.0;
		case GameDifficulty::NORMAL:
		default:
			return 1.5;
	}
}

float Note::powerFactor(double pitch) const {
	return powerFactor(pitch, thresholdForFullScore(), thresholdForNonzeroScore());
}

float Note::powerFactor(double pitch, double thresholdFull, double thresholdNonzero) const {
	if (type == Note::Type::FREESTYLE) return 1.0;
	double error = std::abs(diff(pitch));
	return static_cast<float>(clamp((thresholdNonzero - error)/(thresholdNonzero - thresholdFull), 0.0, 1.0));
}

Duration::Duration(): begin(getNaN()), end(getNaN()) {}

DanceTrack::DanceTrack(std::string& description, Notes& notes) : description(description), notes(notes) {}

VocalTrack::VocalTrack(std::string name) : name(name) {reload();}

void VocalTrack::reload() {
	notes.clear();
	lineBegins.clear();
	m_scoreFactor = 0.0;
	noteMin = std::numeric_limits<float>::max();
	noteMax = std::numeric_limits<float>::min();
	beginTime = endTime = getNaN();
}

void VocalTrack::findLineBegins() {
	lineBegins.clear();
	bool lineStart = true;
	for (auto const& note: notes) {
		if (lineStart) lineBegins.push_back(note.begin);
		lineStart = (note.type == Note::Type::SLEEP);
	}
}

double VocalTrack::nextLineBegin(double from) const {
	auto it = std::find_if(lineBegins.begin(), lineBegins.end(), [from](double begin) { return begin >= from; });
	return it == lineBegins.end() ? getNaN() : *it;
}
