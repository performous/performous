#include "player.hh"

#include "microphones.hh"

#include <cstddef>
#include <utility>

Player::Player(VocalTrack& vocal, std::unique_ptr<ToneSource> tones):
	  m_tones(std::move(tones)), m_color(getMicrophoneColor(m_tones->getId())),
	  m_engine(vocal, m_color, static_cast<std::size_t>(vocal.endTime / VocalEngine::TIMESTEP)) // The space required for pitch frames
{}

void Player::prepare() {
	m_tones->prepare();
}

std::string const& Player::getId() const {
	return m_tones->getId();
}

void Player::update(VocalEngine::Settings const& settings) {
	m_engine.settings = settings; // The difficulty can change during a song
	if (m_engine.update(m_tones->sung())) m_ratedLines.fetch_add(1, std::memory_order_release); // After the score of the line is stored
}

double Player::feedback() const {
	unsigned const rated = m_ratedLines.load(std::memory_order_acquire);
	if (rated != m_shownLines) {
		m_shownLines = rated;
		m_feedbackFader.setValue(1.0);
	}
	return m_feedbackFader.get();
}
