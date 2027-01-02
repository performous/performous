#pragma once

#ifdef USE_WEBSERVER
#include "requesthandler.hh"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

class Game;
class Songs;

class WebServer
{
public:
	WebServer(Game &game, Songs& songs);
	~WebServer();
	static bool enabled() { return true; }
	/// Copy the current (non-thread-safe) config into the atomic members the background
	/// threads read. The main thread calls this each frame, so the threads never touch
	/// config themselves (review item 2).
	void syncSettings();

private:
	/// Server thread: manages the webserver lifecycle. Waits for the access setting to
	/// be enabled, then serves on it. When the server stops (by the watcher on a setting
	/// change, or by the destructor), it restarts if the setting is still enabled, or goes
	/// back to waiting if it was disabled — so configuration changes take effect without
	/// restarting Performous (issue #1161).
	void RunServer();
	/// Watcher thread: polls the access setting and stops the running server when it
	/// changes, so RunServer can rebind on the new interface. The serve loop blocks, so
	/// this independent poll is what makes setting changes react while the server is up.
	void WatchAccess();
	bool StartServer(int access, int tried, bool fallbackPortInUse);
	/// This computer's IPv4 address on the network, empty if it has none
	std::string getIPaddr();
	std::unique_ptr<std::thread> m_serverThread;
	std::unique_ptr<std::thread> m_watchThread;
	/// The running server, guarded by m_serverMutex (read/written from two threads).
	std::shared_ptr<RequestHandler> m_server;
	std::mutex m_serverMutex;
	/// Atomic copies of the settings, written by syncSettings() on the main thread and
	/// read by the background threads (review item 2). config is not thread-safe, so the
	/// threads must never read it directly.
	std::atomic<int> m_access{0};  ///< 0 disabled, 1 localhost, 2 all connections
	std::atomic<int> m_port{8000};
	std::atomic<int> m_fallbackPort{8001};
	/// Set by ~WebServer() to abort retry sleeps and stop starting new servers.
	std::atomic<bool> m_stopRequested{false};
	/// Guards m_stopRequested; used to wait (and wake) between retry attempts.
	std::mutex m_stopMutex;
	std::condition_variable m_stopCv;
	Game& m_game;
	Songs& m_songs;
};

#else
class Songs;
class Game;

class WebServer
{
public:
	WebServer(Game&, Songs&) {}
	static bool enabled() { return false; }
};
#endif
