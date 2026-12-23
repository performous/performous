#pragma once

#include "vocalengine.hh"

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

class Audio;
class Database;
class VocalTrack;

/// performous engine
class Engine {
  public:
	/// Options read from the configuration. The engine thread must not read it itself: the main thread may be changing it.
	struct Settings {
		double latency = 0.0; ///< Round-trip latency from the audio output to the microphones (seconds)
		VocalEngine::Settings scoring;
	};

  private:
	Audio& m_audio;
	double m_time;
	std::atomic<bool> m_quit{ false };
	Database& m_database;
	mutable std::mutex m_settingsMutex; ///< Protects m_settings
	Settings m_settings;
	Settings settings() const;
	std::unique_ptr<std::thread> m_thread;

  public:
	typedef std::vector<VocalTrack*> VocalTrackPtrs;
	static const double TIMESTEP;  ///< The duration of one engine time step in seconds
	/// Construct an engine thread with vocal tracks and players specified by parameters
	Engine(Audio& audio, VocalTrackPtrs vocals, Database& database, Settings const& settings);
	~Engine() { kill(); }
	/// Change the settings, from the next time step on
	void setSettings(Settings const& settings);
	/// Terminates processing
	void kill() { 
		m_quit = true;
		if (m_thread->joinable()) m_thread->join();
		}
	/** Used internally for std::thread. Do not call this yourself. (std::thread requires this to be public). **/
	void operator()();
};
