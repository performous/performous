#pragma once

#ifdef USE_WEBSERVER
#include "requesthandler.hh"

#include <memory>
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
	void StartServer(int tried, bool fallbackPortInUse);
	/// This computer's IPv4 address on the network, empty if it has none
	std::string getIPaddr();
	std::shared_ptr<std::thread> m_serverThread;
	std::shared_ptr<RequestHandler> m_server;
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
