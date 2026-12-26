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

void WebServer::StartServer(int tried, bool fallbackPortInUse) {
	// Bail out immediately if shutdown was requested (e.g. while waiting between retries).
	if (m_stopRequested) return;

	if (tried > 2) {
		if (fallbackPortInUse == false) {
			SpdLogger::error(LogSystem::WEBSERVER, "Couldn't start webserver after 3 tries. Will now try fallback port.");
			// not changing this message for now because it's potentially translatable.
			m_game.notificationFromWebserver("Couldn't start webserver tried 3 times. Trying fallback port...");
			StartServer(0, true);
			return;
		}
		SpdLogger::error(LogSystem::WEBSERVER, "Couldn't start webserver after 3 tries, using the normal and fallback ports.");
		m_game.notificationFromWebserver("Couldn't start webserver.");
		return;
	}

	const int port = fallbackPortInUse ? static_cast<int>(config["game/webserver_fallback_port"].ui())
	                                   : static_cast<int>(config["game/webserver_port"].ui());
	bool const localOnly = config["game/webserver_access"].ui() == 1;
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
			if (m_stopRequested) return;  // Shutdown raced in ahead of the bind.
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
	} catch (std::exception& e) {
		{
			std::lock_guard<std::mutex> lock(m_serverMutex);
			m_server.reset();
		}
		if (m_stopRequested) return;  // Shutting down; do not retry.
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
		if (m_stopRequested) return;
		StartServer(tried, fallbackPortInUse);
	}
}

WebServer::WebServer(Game &game, Songs& songs)
: m_game(game), m_songs(songs)
{
	// The supervisor and watcher threads run regardless of the initial setting, so
	// that enabling the webserver later from the Game configuration menu also takes
	// effect without restarting Performous (issue #1161).
	m_serverThread = std::make_unique<std::thread>([this] { RunServer(); });
	m_watchThread = std::make_unique<std::thread>([this] { WatchAccess(); });
}

/// Supervises the server for the lifetime of the WebServer. Waits for the access
/// setting to be enabled, then serves; when the setting changes, rebinds so the new
/// interface takes effect without restarting Performous (issue #1161). If the server
/// becomes unavailable for a reason a restart cannot fix (e.g. a taken port), the
/// server thread ends.
void WebServer::RunServer() {
	for (;;) {
		int lastAccess = static_cast<int>(config["game/webserver_access"].ui());
		// Wait until the webserver is enabled, waking early on shutdown.
		while (!m_stopRequested && lastAccess == 0) {
			std::unique_lock<std::mutex> lock(m_stopMutex);
			m_stopCv.wait_for(lock, 500ms, [this] { return m_stopRequested.load(); });
			lastAccess = static_cast<int>(config["game/webserver_access"].ui());
		}
		if (m_stopRequested) break;
		// Serve on the current configuration. This returns when the server is
		// stopped — by WatchAccess() when the access setting changes, or by
		// ~WebServer() during shutdown. StartServer() handles port retries and the
		// fallback port.
		StartServer(0, false);
		if (m_stopRequested) break;
		// The serve loop returned without a shutdown request. If the access setting
		// changed, loop back to rebind on the new setting (the wait loop above only
		// blocks while the setting is 0, so a non-zero change rebinds immediately).
		// If it did not change, the server is unavailable for a reason a restart
		// cannot fix (e.g. a taken port), so end the server thread, as before.
		int const access = static_cast<int>(config["game/webserver_access"].ui());
		if (access == lastAccess) break;
	}
}

/// Polls the access setting and stops the current listener when it changes, so that
/// RunServer() restarts the server on the new interface (issue #1161).
void WebServer::WatchAccess() {
	int lastAccess = static_cast<int>(config["game/webserver_access"].ui());
	while (!m_stopRequested) {
		// Wait for the setting to change, waking early on shutdown.
		{
			std::unique_lock<std::mutex> lock(m_stopMutex);
			m_stopCv.wait_for(lock, 500ms, [this] { return m_stopRequested.load(); });
		}
		if (m_stopRequested) break;
		int const access = static_cast<int>(config["game/webserver_access"].ui());
		if (access == lastAccess) continue;
		lastAccess = access;
		// Stop the current listener so RunServer() restarts the server on the new
		// setting. If access became 0 (disabled), there may be no listener to stop;
		// RunServer() then stops restarting on its own.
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
