#pragma once

#include "vocalengine.hh"

#include <atomic>
#include <functional>
#include <list>
#include <mutex>
#include <thread>

struct Player;

/// Advances the players through the song, in a thread of its own: at every time step it takes what each one sings and scores it.
/// It knows nothing of the audio, the microphones, the database or the configuration: the song position comes from
/// a function, and the voices from the players' ToneSource.
class Engine {
  public:
	/// Options read from the configuration. The engine thread must not read it itself: the main thread may be changing it.
	struct Settings {
		double latency = 0.0; ///< Round-trip latency from the audio output to the microphones (seconds)
		VocalEngine::Settings scoring;
	};
	/// Gives the position in the song (seconds), NaN when not known. Called from the engine thread.
	using Clock = std::function<double()>;

	static const double TIMESTEP;  ///< The duration of one engine time step in seconds

	/// The players must outlive the engine, and not be added or removed until it is stopped
	Engine(std::list<Player>& players, Clock clock, Settings const& settings);
	~Engine() { kill(); }
	Engine(Engine const&) = delete;
	Engine& operator=(Engine const&) = delete;
	/// Start the engine thread
	void start();
	/// Terminates processing
	void kill();
	/// Change the settings, from the next time step on
	void setSettings(Settings const& settings);
	/// Do the next time step if the song has reached it. Returns how long to wait before calling it again (seconds),
	/// 0 if a step was done. The engine thread calls it; tests can call it themselves instead of start().
	double step();

  private:
	void run();
	Settings settings() const;

	std::list<Player>& m_players;
	Clock m_clock;
	double m_time = 0.0; ///< Song time of the next step
	std::atomic<bool> m_quit{ false };
	mutable std::mutex m_settingsMutex; ///< Protects m_settings
	Settings m_settings;
	std::thread m_thread;
};
