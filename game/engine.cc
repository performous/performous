#include "engine.hh"

#include "chrono.hh"
#include "log.hh"
#include "player.hh"

#include <algorithm>
#include <exception>
#include <utility>

const double Engine::TIMESTEP = VocalEngine::TIMESTEP;

Engine::Engine(std::list<Player>& players, Clock clock, Settings const& settings):
  m_players(players), m_clock(std::move(clock)), m_settings(settings)
{}

void Engine::start() {
	m_thread = std::thread([this] { run(); });
}

void Engine::kill() {
	m_quit = true;
	if (m_thread.joinable()) m_thread.join();
}

void Engine::setSettings(Settings const& settings) {
	std::lock_guard<std::mutex> l(m_settingsMutex);
	m_settings = settings;
}

Engine::Settings Engine::settings() const {
	std::lock_guard<std::mutex> l(m_settingsMutex);
	return m_settings;
}

double Engine::step() {
	Settings const current = settings();
	for (Player& player: m_players) player.prepare();
	double t = m_clock() - current.latency;
	double timeLeft = m_time - t;
	if (timeLeft != timeLeft || timeLeft > 1.0) timeLeft = 1.0;  // FIXME: Workaround for NaN values and other weirdness (should fix the weirdness instead)
	if (timeLeft > 0.0) return std::min(TIMESTEP, timeLeft);
	for (Player& player: m_players) player.update(current.scoring);
	m_time += TIMESTEP;
	return 0.0;
}

void Engine::run() try {
	while (!m_quit) {
		double const wait = step();
		if (wait > 0.0) std::this_thread::sleep_for(wait * 1s);
	}
} catch (std::exception const& e) {
	// An exception escaping a thread function calls std::terminate: stop scoring instead of killing the game
	SpdLogger::error(LogSystem::SINGING, "Singing engine stopped, exception={}", e.what());
}
