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

private:
	/// Supervises the server for the lifetime of the WebServer: runs the listen loop
	/// and re-binds the server when the access setting changes, so configuration takes
	/// effect without restarting Performous (issue #1161).
	void RunServer();
	/// Polls the access setting and stops the listener when it changes, so RunServer()
	/// can rebind on the new setting (issue #1161).
	void WatchAccess();
	void StartServer(int tried, bool fallbackPortInUse);
	/// This computer's IPv4 address on the network, empty if it has none
	std::string getIPaddr();
	std::unique_ptr<std::thread> m_serverThread;
	/// The running server, guarded by m_serverMutex (read/written from two threads).
	std::shared_ptr<RequestHandler> m_server;
	std::mutex m_serverMutex;
	/// Set by ~WebServer() to abort retry sleeps and stop starting new servers.
	std::atomic<bool> m_stopRequested{false};
	/// Guards m_stopRequested; used to wait (and wake) between retry attempts.
	std::mutex m_stopMutex;
	std::condition_variable m_stopCv;
	/// The watcher thread that stops the listener when the access setting changes,
	/// so RunServer() can rebind on the new setting (issue #1161).
	std::unique_ptr<std::thread> m_watchThread;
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
