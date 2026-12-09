#include "player.hh"

#include "analyzer.hh"
#include "microphones.hh"

Player::Player(VocalTrack& vocal, Analyzer& analyzer, size_t frames):
	  m_analyzer(analyzer), m_color(getMicrophoneColor(m_analyzer.getId())), m_engine(vocal, m_color, frames),
	  m_feedbackFader(0.0, 2.0)
{}

void Player::prepare() {
	m_analyzer.process();
}

std::string const& Player::getId() const {
	return m_analyzer.getId();
}

void Player::update() {
	// The difficulty can change during a song
	m_engine.settings.thresholdFull = thresholdForFullScore();
	m_engine.settings.thresholdNonzero = thresholdForNonzeroScore();
	// Get the currently sung tone
	Tone const* t = m_analyzer.findTone();
	std::optional<VocalEngine::Sung> sung;
	if (t) sung = VocalEngine::Sung{t->freq, t->stabledb};
	if (m_engine.update(sung)) m_feedbackFader.setValue(1.0);
}
