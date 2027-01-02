#pragma once

#include <string>

#ifdef USE_WEBSERVER

#include <nlohmann/json.hpp>

// On Apple, the system cpp-httplib package (MacPorts) defines
// CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN / CPPHTTPLIB_USE_NON_BLOCKING_GETADDRINFO,
// which make httplib.h include <CFNetwork/CFHost.h>. That drags the legacy
// MacTypes.h typedefs Size/Duration into the global namespace, colliding with
// Performous's own struct Size (graphic/size.hh) and struct Duration (notes.hh).
// Neither macro changes any class layout, so dropping them is ABI-safe against
// a precompiled library; both only affect TLS client-cert loading and async DNS
// internals, which our server-only webserver never uses. #undef is used as a
// guaranteed guard even if the defines leak in through package configs.
#undef CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN
#undef CPPHTTPLIB_USE_NON_BLOCKING_GETADDRINFO
// Recent versions turn the Keychain on by themselves when built with OpenSSL.
#ifndef CPPHTTPLIB_DISABLE_MACOSX_AUTOMATIC_ROOT_CERTIFICATES
#define CPPHTTPLIB_DISABLE_MACOSX_AUTOMATIC_ROOT_CERTIFICATES
#endif

#include <httplib.h>

#include <memory>
#include <mutex>
#include <string>

class Game;
class Songs;
class Song;
class ScreenPlaylist;

class RequestHandler {
public:
	RequestHandler(Game& game, const std::string& host, int port, Songs& songs);
	~RequestHandler() = default;

	// Blocking listen; returns when the server is stopped.
	void listen();
	// Bind the socket only, without serving. Returns false on failure. Lets the
	// caller announce the address once the port is actually bound, before the
	// blocking serve loop starts.
	bool bind_to_port();
	// Start serving on a socket previously bound with bind_to_port(). Blocks until
	// the server is stopped. Returns false if serving could not be started.
	bool listen_after_bind();
	// Stop the listener (safe to call from another thread).
	void stop();
	// True while the listener thread is serving requests.
	bool is_running() const;

private:
	void setupRoutes();

	// API handlers, return httplib status code; body set via res.
	void handleGetDatabase(const httplib::Request& req, httplib::Response& res);
	void handleLanguage(const httplib::Request& req, httplib::Response& res);
	void handleGetCurrentPlaylist(const httplib::Request& req, httplib::Response& res);
	void handlePlaylistTimeout(const httplib::Request& req, httplib::Response& res);

	void handleAdd(const httplib::Request& req, httplib::Response& res);
	void handleRemove(const httplib::Request& req, httplib::Response& res);
	void handleSetPosition(const httplib::Request& req, httplib::Response& res);
	void handleSearch(const httplib::Request& req, httplib::Response& res);

	static nlohmann::json extractJson(const httplib::Request& req);
	/// Serialise one song for the API. includeName adds the composite "artist title"
	/// "name" field, which only the database listing carries (search/playlist do not).
	static nlohmann::json songToJson(const Song& song, bool includeName);
	nlohmann::json songsToJson() const;
	std::shared_ptr<Song> getSongFromJson(const nlohmann::json& doc) const;
	static std::map<std::string, std::string> generateLocaleDict();
	static std::vector<std::string> getTranslationKeys();

	std::unique_ptr<httplib::Server> m_server;
	std::string m_bindHost;
	int m_bindPort = 0;
	/// Serialises the API handlers against each other. The handlers mutate the
	/// shared Songs filtered view (setFilter/sorting) and the current playlist,
	/// which are not safe for concurrent mutation. httplib serves connections on a
	/// multi-threaded pool, so without this two handlers (or a handler and a second
	/// request) could run at the same time and race. Locking here keeps the old
	/// single-worker behaviour for the handlers themselves, but — unlike a
	/// one-thread task queue — it does not make idle keep-alive connections block
	/// the accept loop or static-file serving, which is what froze the web UI in
	/// the browser. Read-only handlers (language, playlist timeout, static files)
	/// do not take this lock.
	std::mutex m_handlerMutex;
	Game& m_game;
	Songs& m_songs;
};

#else
class Songs;
class Game;

class RequestHandler {
public:
	RequestHandler(Game&, const std::string&, int, Songs&) {}
};
#endif
