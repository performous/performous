#include "player.hh"

#include "analyzer.hh"
#include "microphones.hh"

Player::Player(VocalTrack& vocal, Analyzer& analyzer, size_t frames):
	  m_analyzer(analyzer), m_color(getMicrophoneColor(m_analyzer.getId())), m_engine(vocal, m_color, frames)
{}

void Player::prepare() {
	m_analyzer.process();
}

std::string const& Player::getId() const {
	return m_analyzer.getId();
}

void Player::update(VocalEngine::Settings const& settings) {
	m_engine.settings = settings; // The difficulty can change during a song
	// Get the currently sung tone
	Tone const* t = m_analyzer.findTone();
	std::optional<VocalEngine::Sung> sung;
	if (t) sung = VocalEngine::Sung{t->freq, t->stabledb};
	if (m_engine.update(sung)) m_ratedLines.fetch_add(1, std::memory_order_release); // After the score of the line is stored
}

double Player::feedback() const {
	unsigned const rated = m_ratedLines.load(std::memory_order_acquire);
	if (rated != m_shownLines) {
		m_shownLines = rated;
		m_feedbackFader.setValue(1.0);
	}
	return m_feedbackFader.get();
}
