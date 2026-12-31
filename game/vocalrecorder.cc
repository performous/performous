#include "vocalrecorder.hh"

#include <nlohmann/json.hpp>

#include <string>

VocalRecorder::VocalRecorder() {
	m_entries.reserve(30000); // 5 minutes of singing
}

void VocalRecorder::step(VocalEngine const& engine, std::optional<VocalEngine::Sung> const& sung, bool rated) {
	std::lock_guard<std::mutex> l(m_mutex);
	auto const& settings = engine.settings;
	if (!m_settings || m_settings->thresholdFull != settings.thresholdFull || m_settings->thresholdNonzero != settings.thresholdNonzero) {
		m_settings = settings;
		m_entries.push_back({'t', settings.thresholdFull, settings.thresholdNonzero});
	}
	if (sung) m_entries.push_back({'n', sung->freq, 0.0});
	else if (!m_entries.empty() && m_entries.back().type == 'q') m_entries.back().a += 1.0;
	else m_entries.push_back({'q', 1.0, 0.0});
	if (!rated && engine.pos() % STATE_STEPS != 0) return;
	double const score = engine.score(), line = engine.prevLineScore();
	if (score == m_score && line == m_prevLineScore) return;
	m_score = score;
	m_prevLineScore = line;
	m_entries.push_back({'s', score, line});
}

nlohmann::json VocalRecorder::entries() const {
	std::lock_guard<std::mutex> l(m_mutex);
	auto out = nlohmann::json::array();
	char last = 0;
	for (auto const& e: m_entries) {
		switch (e.type) {
		  case 't': out.push_back({"t", e.a, e.b}); break;
		  case 'n':
			if (last == 'n') out.back().push_back(e.a);
			else out.push_back({"n", e.a});
			break;
		  case 'q': out.push_back({"q", static_cast<unsigned>(e.a)}); break;
		  case 's': out.push_back({"s", e.a, e.b}); break;
		  default: break;
		}
		last = e.type;
	}
	return out;
}

nlohmann::json vocalTrackToJson(VocalTrack const& track) {
	auto notes = nlohmann::json::array();
	for (auto const& n: track.notes)
		notes.push_back({n.begin, n.end, n.note, n.notePrev, std::string(1, static_cast<char>(n.type))});
	return {{"notes", notes}, {"scoreFactor", track.m_scoreFactor}, {"endTime", track.endTime}};
}
