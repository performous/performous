#include "webserver.hh"

#include "game.hh"
#include "log.hh"
#include "platform.hh"

#ifdef USE_WEBSERVER
#include <boost/asio.hpp>

#ifdef _WIN32
#include <winsock2.h>  // Before iphlpapi.h, which needs its types
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <vector>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

using namespace std::chrono_literals;

namespace {
	/// The address as text if other devices on the network could connect to it, otherwise empty.
	std::string usableAddress(sockaddr const* address) {
		if (!address || address->sa_family != AF_INET) return {};  // The webserver listens on IPv4
		auto const ip = boost::asio::ip::address_v4(ntohl(reinterpret_cast<sockaddr_in const*>(address)->sin_addr.s_addr));
		bool const selfAssigned = (ip.to_uint() >> 16) == 0xA9FE;  // 169.254.x.x: there is no working network
		if (ip.is_loopback() || ip.is_unspecified() || selfAssigned) return {};
		return ip.to_string();
	}

	/// The first usable IPv4 address of a network interface that is up, empty if there is none. Leaves out loopback and
	/// point-to-point interfaces (VPNs), where no phone would be.
	std::string interfaceAddress() {
		std::string result;
#ifdef _WIN32
		ULONG const flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
		ULONG size = 16 * 1024;
		std::vector<IP_ADAPTER_ADDRESSES> buffer;
		ULONG status = ERROR_BUFFER_OVERFLOW;
		for (int i = 0; i < 3 && status == ERROR_BUFFER_OVERFLOW; ++i) {  // It sets size to what it needs
			buffer.resize(size / sizeof(IP_ADAPTER_ADDRESSES) + 1);
			status = GetAdaptersAddresses(AF_INET, flags, nullptr, buffer.data(), &size);
		}
		if (status != NO_ERROR) return {};
		for (auto const* adapter = buffer.data(); adapter && result.empty(); adapter = adapter->Next) {
			if (adapter->OperStatus != IfOperStatusUp) continue;
			if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || adapter->IfType == IF_TYPE_PPP || adapter->IfType == IF_TYPE_TUNNEL) continue;
			for (auto const* unicast = adapter->FirstUnicastAddress; unicast && result.empty(); unicast = unicast->Next) {
				result = usableAddress(unicast->Address.lpSockaddr);
			}
		}
#else
		ifaddrs* list = nullptr;
		if (getifaddrs(&list) != 0) return {};
		for (auto const* entry = list; entry && result.empty(); entry = entry->ifa_next) {
			bool const up = (entry->ifa_flags & IFF_UP) && (entry->ifa_flags & IFF_RUNNING);
			if (!up || (entry->ifa_flags & IFF_LOOPBACK) || (entry->ifa_flags & IFF_POINTOPOINT)) continue;
			result = usableAddress(entry->ifa_addr);
		}
		freeifaddrs(list);
#endif
		return result;
	}
}

/// Starts the webserver on the given access value (0 disabled, 1 localhost, 2 all).
/// Binds, publishes the address, and serves until stopped. Returns true if the server
/// gave up (both ports unavailable), false if it was stopped or shut down. The caller
/// (RunServer) uses this to distinguish a permanent failure from a settings change.
bool WebServer::StartServer(int access, int tried, bool fallbackPortInUse) {
	// Bail out immediately if shutdown was requested (e.g. while waiting between retries).
	if (m_stopRequested) return false;

	if (tried > 2) {
		if (fallbackPortInUse == false) {
			SpdLogger::error(LogSystem::WEBSERVER, "Couldn't start webserver after 3 tries. Will now try fallback port.");
			// not changing this message for now because it's potentially translatable.
			m_game.notificationFromWebserver("Couldn't start webserver tried 3 times. Trying fallback port...");
			return StartServer(access, 0, true);
		}
		SpdLogger::error(LogSystem::WEBSERVER, "Couldn't start webserver after 3 tries, using the normal and fallback ports.");
		m_game.notificationFromWebserver("Couldn't start webserver.");
		return true;  // Gave up: both ports unavailable.
	}

	// Read the port from the atomic copy, never from config (review item 2).
	const int port = fallbackPortInUse ? m_fallbackPort.load() : m_port.load();
	// 1 = localhost only, anything else (0 disabled, 2 all) binds all interfaces. 0 never
	// reaches here: RunServer only calls StartServer with a non-zero access value.
	bool const localOnly = access == 1;
	std::string host;
	std::string displayAddr;
	if (localOnly) {
		host = "127.0.0.1";
		displayAddr = fmt::format("http://{}:{}", host, port);
		SpdLogger::notice(LogSystem::WEBSERVER, "Starting local server on IP={}", displayAddr);
	} else {
		// cpp-httplib binds sockets directly, so no http.sys/admin
		// privileges are required on Windows either.
		host = "0.0.0.0";
		displayAddr = fmt::format("http://{}:{}", host, port);
		SpdLogger::notice(LogSystem::WEBSERVER, "Starting public server on IP={}", displayAddr);
	}

	try {
		auto server = std::make_shared<RequestHandler>(m_game, host, port, m_songs);
		// Bind and publish under the same lock acquisition as ~WebServer()'s stop(),
		// so the destructor can never miss a server that is binding or already bound.
		// Binding is quick (a listen() syscall); the blocking serve loop starts only
		// after the lock is released. Only announce the address to the UI once the
		// socket is actually bound, so a taken port does not show the address and
		// then the error.
		{
			std::lock_guard<std::mutex> lock(m_serverMutex);
			if (m_stopRequested) return false;  // Shutdown raced in ahead of the bind.
			if (!server->bind_to_port()) {
				throw std::runtime_error("Failed to bind webserver on " + host + ":" + std::to_string(port));
			}
			m_server = server;
		}
		// Without an address on the network, or when not listening there, only this computer can connect
		// (127.0.0.1, not localhost: Windows may reject requests for a host other than the one in addr)
		std::string const ip = localOnly ? std::string() : getIPaddr();
		bool const reachable = !ip.empty();
		m_game.notificationFromWebserver("http://" + (reachable ? ip : "127.0.0.1") + ":" + std::to_string(port), reachable);
		if (!server->listen_after_bind()) {
			throw std::runtime_error("Failed to start listening on " + host + ":" + std::to_string(port));
		}
		// Clear the published server once listen_after_bind() returns (stopped).
		{
			std::lock_guard<std::mutex> lock(m_serverMutex);
			if (m_server == server) m_server.reset();
		}
		return false;  // Stopped, not a permanent failure.
	} catch (std::exception& e) {
		{
			std::lock_guard<std::mutex> lock(m_serverMutex);
			m_server.reset();
		}
		if (m_stopRequested) return false;  // Shutting down; do not retry.
		tried = tried + 1;
		SpdLogger::error(LogSystem::WEBSERVER, "Exception={}. Trying again... (tried {} times).", e.what(), tried);
		std::string message = fmt::format("{}. Trying again... (tried {} times).", e.what(), tried);
		m_game.notificationFromWebserver(message);
		// Wait before retrying, but wake up immediately if shutdown is requested so
		// ~WebServer() does not hang for the full 20 s (and never start a new server
		// whose listen() would then block forever after the game has quit).
		{
			std::unique_lock<std::mutex> lock(m_stopMutex);
			m_stopCv.wait_for(lock, 20s, [this] { return m_stopRequested.load(); });
		}
		if (m_stopRequested) return false;
		return StartServer(access, tried, fallbackPortInUse);
	}
}

/// Copy the current (non-thread-safe) config into the atomic members the background
/// threads read. Called on the main thread each frame (review item 2).
void WebServer::syncSettings() {
	m_access.store(static_cast<int>(config["game/webserver_access"].ui()));
	m_port.store(static_cast<int>(config["game/webserver_port"].ui()));
	m_fallbackPort.store(static_cast<int>(config["game/webserver_fallback_port"].ui()));
}

WebServer::WebServer(Game &game, Songs& songs)
: m_game(game), m_songs(songs)
{
	// Both threads run regardless of the initial setting. The watcher polls the setting
	// and stops the running server when it changes (the serve loop blocks, so this
	// independent poll is what makes setting changes react while the server is up), and
	// the server thread rebinds on the new setting. This makes configuration changes take
	// effect without restarting Performous (issue #1161).
	m_serverThread = std::make_unique<std::thread>([this] { RunServer(); });
	m_watchThread = std::make_unique<std::thread>([this] { WatchAccess(); });
}

/// Server thread. Waits for the access setting to be enabled, then serves on it. When the
/// server stops — by the watcher on a setting change, or by the destructor — it restarts if
/// the setting is still enabled, or goes back to waiting if it was disabled, rather than
/// ending the thread. This is what makes configuration changes take effect without restarting
/// Performous (issue #1161).
void WebServer::RunServer() {
	for (;;) {
		int lastAccess = m_access.load();
		int lastPort = m_port.load();
		int lastFallbackPort = m_fallbackPort.load();
		// Wait until the webserver is enabled, waking early on shutdown.
		while (!m_stopRequested && lastAccess == 0) {
			std::unique_lock<std::mutex> lock(m_stopMutex);
			m_stopCv.wait_for(lock, 500ms, [this] { return m_stopRequested.load(); });
			lastAccess = m_access.load();
		}
		if (m_stopRequested) break;
		// Serve on the current setting. This returns when the server is stopped — by the
		// watcher when the setting changes, or by ~WebServer() during shutdown.
		// StartServer() handles port retries and the fallback port.
		bool const gaveUp = StartServer(lastAccess, 0, false);
		if (m_stopRequested) break;
		// The serve loop returned without a shutdown request. If the access setting or either
		// port changed since the server started, loop back to rebind on the new setting. If
		// nothing changed, the server is unavailable (e.g. a taken port): wait for the setting
		// to change again instead of ending the thread, so toggling the setting is a way to
		// retry (review items 3, 5).
		int const access = m_access.load();
		int const port = m_port.load();
		int const fallbackPort = m_fallbackPort.load();
		bool const changed = access != lastAccess || port != lastPort || fallbackPort != lastFallbackPort;
		if (!changed) {
			if (!gaveUp) break;  // Stopped without a setting change and no failure: end.
			int waitedAccess = access;
			int waitedPort = port;
			int waitedFallbackPort = fallbackPort;
			while (!m_stopRequested
			       && waitedAccess == access && waitedPort == port && waitedFallbackPort == fallbackPort) {
				std::unique_lock<std::mutex> lock(m_stopMutex);
				m_stopCv.wait_for(lock, 500ms, [this] { return m_stopRequested.load(); });
				waitedAccess = m_access.load();
				waitedPort = m_port.load();
				waitedFallbackPort = m_fallbackPort.load();
			}
		}
	}
}

/// Watcher thread. Polls the access setting and the port and stops the running server when
/// either changes, so RunServer can rebind on the new setting (issue #1161). The serve loop
/// blocks while the server runs, so this independent poll is what makes setting changes react
/// while the server is up — a single thread cannot do this (review items 2-4).
void WebServer::WatchAccess() {
	int lastAccess = m_access.load();
	int lastPort = m_port.load();
	int lastFallbackPort = m_fallbackPort.load();
	while (!m_stopRequested) {
		// Wait for a setting to change, waking early on shutdown.
		{
			std::unique_lock<std::mutex> lock(m_stopMutex);
			m_stopCv.wait_for(lock, 500ms, [this] { return m_stopRequested.load(); });
		}
		if (m_stopRequested) break;
		int const access = m_access.load();
		int const port = m_port.load();
		int const fallbackPort = m_fallbackPort.load();
		// Rebind whenever the access setting or either port changed since the server started.
		if (access == lastAccess && port == lastPort && fallbackPort == lastFallbackPort) continue;
		lastAccess = access;
		lastPort = port;
		lastFallbackPort = fallbackPort;
		// Stop the current server so RunServer can rebind on the new setting. If the server
		// is still starting (m_server null) or not yet serving, there is nothing to stop;
		// RunServer's post-serve check then handles the change.
		std::lock_guard<std::mutex> lock(m_serverMutex);
		if (m_server) {
			try {
				m_server->stop();
			} catch (const std::exception& e) {
				SpdLogger::error(LogSystem::WEBSERVER, "Error stopping webserver listener. Exception={}.", e.what());
			}
		}
	}
}

WebServer::~WebServer() {
	// Request shutdown first so the server thread wakes from any retry sleep and
	// does not start a new server after we have begun tearing down.
	{
		std::lock_guard<std::mutex> lock(m_stopMutex);
		m_stopRequested = true;
	}
	m_stopCv.notify_all();
	// Stop the listener (if one is bound) so listen_after_bind() returns.
	{
		std::lock_guard<std::mutex> lock(m_serverMutex);
		if (m_server) {
			try {
				m_server->stop();
			} catch (const std::exception& e) {
				SpdLogger::error(LogSystem::WEBSERVER, "Error stopping webserver. Exception={}.", e.what());
			}
		}
	}
	if (m_serverThread && m_serverThread->joinable()) {
		m_serverThread->join();
	}
	if (m_watchThread && m_watchThread->joinable()) {
		m_watchThread->join();
	}
}

std::string WebServer::getIPaddr() {
	// The address used to reach the internet is the right one if there are several. Nothing is sent.
	try {
		boost::asio::io_context netService;
		boost::asio::ip::udp::resolver resolver(netService);
		auto endpoints = resolver.resolve("1.1.1.1", "80");
		boost::asio::ip::udp::endpoint ep = endpoints.begin()->endpoint();
		boost::asio::ip::udp::socket socket(netService);
		socket.connect(ep);
		boost::asio::ip::address addr = socket.local_endpoint().address();
		return addr.to_string();
	} catch(std::exception const&) {
		// No route to the internet, but there may still be a local network
		return interfaceAddress();
	}
}
#endif
