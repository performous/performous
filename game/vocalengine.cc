#include "vocalengine.hh"

#include "musicalscale.hh"
#include "util.hh"

#include <algorithm>
#include <cmath>

VocalEngine::VocalEngine(VocalTrack& vocal, Color color, std::size_t frames):
	m_vocal(vocal), m_color(color), m_pitch(frames, std::make_pair(getNaN(), -getInf())), m_scoreIt(m_vocal.notes.begin())
{
	// Initialize note powers
	for (Notes::const_iterator it = m_vocal.notes.begin(); it != m_vocal.notes.end(); ++it) it->power = 0.0f;
}

bool VocalEngine::update(std::optional<Sung> sung) {
	if (m_pos == m_pitch.size()) return false; // End of song already
	bool rated = false;
	if (sung) sung->freq = m_vocal.originalFreq(sung->freq); // The notes are in the original key
	double beginTime = TIMESTEP * static_cast<double>(m_pos);
	// Store the currently sung tone in the pitch data (also control inactivity timer)
	if (sung) {
		m_activitytimer = 1000;
		m_pitch[m_pos++] = std::make_pair(sung->freq, sung->db);
	} else {
		if (m_activitytimer > 0) --m_activitytimer;
		m_pitch[m_pos++] = std::make_pair(getNaN(), -getInf());
	}
	double endTime = TIMESTEP * static_cast<double>(m_pos);
	// Iterate over all the notes that are considered for this timestep
	while (m_scoreIt != m_vocal.notes.end()) {
		if (endTime < m_scoreIt->begin) break;  // The note begins later than on this timestep
		// If tone was detected, calculate score
		m_scoreIt->power = m_scoreIt->power * static_cast<float>(std::pow(0.05, m_scoreIt->clampDuration(beginTime, endTime)));  // Fade glow
		if (sung) {
			double note = MusicalScale(m_vocal.scale).setFreq(sung->freq).getNote();
			// Add score
			double score_addition = m_vocal.m_scoreFactor * m_scoreIt->score(note, beginTime, endTime, settings.thresholdFull, settings.thresholdNonzero);
			m_score += score_addition;
			m_noteScore += score_addition;
			m_lineScore += score_addition;
			// Add power if already on the note
			m_scoreIt->power = std::max(m_scoreIt->power.get(), m_scoreIt->powerFactor(note, settings.thresholdFull, settings.thresholdNonzero));
		}
		// If a row of lyrics ends, calculate how well it went
		if (m_scoreIt->type == Note::Type::SLEEP) {
			rated |= calcRowRank();
		} else {
			m_maxLineScore = 0; // Not in SLEEP note anymore, so reset maximum
		}
		if (endTime < m_scoreIt->end) break;  // The note continues past this timestep
		// Check if we got a star
		if ((m_scoreIt->type == Note::Type::NORMAL || m_scoreIt->type == Note::Type::SLIDE || m_scoreIt->type == Note::Type::GOLDEN || m_scoreIt->type == Note::Type::GOLDENRAP)
		  && (m_noteScore / m_vocal.m_scoreFactor / m_scoreIt->maxScore() > 0.8)) {
			m_scoreIt->stars.add(m_color);
		}
		m_noteScore = 0; // Reset noteScore as we are moving on to the next one
		m_scoreIt->power = 0.0; // Remove glow
		++m_scoreIt;
	}
	if (m_scoreIt == m_vocal.notes.end()) rated |= calcRowRank();
	m_score = clamp(m_score, 0.0, 1.0);
	return rated;
}

bool VocalEngine::calcRowRank() {
	if (m_maxLineScore != 0) return false; // The maximum has already been calculated for this SLEEP
	bool rated = false;
	m_prevLineScore = m_lineScore;
	// Calculate max score of the completed row
	Notes::const_reverse_iterator maxScoreIt(m_scoreIt);
	while (maxScoreIt != m_vocal.notes.crend() && maxScoreIt->type != Note::Type::SLEEP) {
		m_maxLineScore += m_vocal.m_scoreFactor * maxScoreIt->maxScore();
		maxScoreIt++;
	}
	if (m_maxLineScore > 0) {
		m_prevLineScore /= m_maxLineScore;
		rated = true;
	} else {
		m_prevLineScore = -1.0;
	}
	m_lineScore = 0;
	return rated;
}
