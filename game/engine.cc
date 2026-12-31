#include "engine.hh"

#include "audio.hh"
#include "analyzer.hh"
#include "song.hh"
#include "database.hh"
#include "log.hh"
#include <iostream>
#include <list>

const double Engine::TIMESTEP = VocalEngine::TIMESTEP;

Engine::Engine(Audio& audio, VocalTrackPtrs vocals, Database& database, Settings const& settings):
  m_audio(audio), m_time(), m_quit(), m_database(database), m_settings(settings)
{
	auto& analyzers = m_audio.analyzers();
	if (analyzers.size() != vocals.size()) throw std::logic_error("Engine requires the same number of vocal tracks as there are analyzers.");
	// Clear old player information
	m_database.cur.clear();
	m_database.scores.clear();
	unsigned i = 0;
	for (Analyzer& a: analyzers) {
		// Calculate the space required for pitch frames
		size_t frames = static_cast<size_t>(vocals[i]->endTime / Engine::TIMESTEP);
		m_database.cur.emplace_back(*vocals[i], a, frames);
		++i;
	}
	m_thread.reset(new std::thread(std::ref(*this)));
}

void Engine::setSettings(Settings const& settings) {
	std::lock_guard<std::mutex> l(m_settingsMutex);
	m_settings = settings;
}

Engine::Settings Engine::settings() const {
	std::lock_guard<std::mutex> l(m_settingsMutex);
	return m_settings;
}

void Engine::operator()() try {
	while (!m_quit) {
		Settings const current = settings();
		for (Player& player: m_database.cur) player.prepare();
		double t = m_audio.getPosition() - current.latency;
		double timeLeft = m_time - t;
		if (timeLeft != timeLeft || timeLeft > 1.0) timeLeft = 1.0;  // FIXME: Workaround for NaN values and other weirdness (should fix the weirdness instead)
		if (timeLeft > 0.0) { std::this_thread::sleep_for(std::min(TIMESTEP, timeLeft) * 1s); continue; }
		for (Player& player: m_database.cur) player.update(current.scoring);
		m_time += TIMESTEP;
	}
} catch (std::exception const& e) {
	// An exception escaping a thread function calls std::terminate: stop scoring instead of killing the game
	SpdLogger::error(LogSystem::SINGING, "Singing engine stopped, exception={}", e.what());
}
