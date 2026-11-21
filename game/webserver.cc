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
		displayAddr = "http://" + host + ":" + std::to_string(port);
		SpdLogger::notice(LogSystem::WEBSERVER, "Starting local server on IP={}", displayAddr);
	} else {
		// cpp-httplib binds sockets directly, so no http.sys/admin
		// privileges are required on Windows either.
		host = "0.0.0.0";
		displayAddr = "http://" + host + ":" + std::to_string(port);
		SpdLogger::notice(LogSystem::WEBSERVER, "Starting public server on IP={}", displayAddr);
	}

	try {
		m_server = std::make_shared<RequestHandler>(m_game, host, port, m_songs);
		// Without an address on the network, or when not listening there, only this computer can connect
		// (127.0.0.1, not localhost: Windows may reject requests for a host other than the one in addr)
		std::string const ip = localOnly ? std::string() : getIPaddr();
		bool const reachable = !ip.empty();
		m_game.notificationFromWebserver("http://" + (reachable ? ip : "127.0.0.1") + ":" + std::to_string(port), reachable);
		// listen() blocks until the server is stopped or binding fails.
		m_server->listen();
	} catch (std::exception& e) {
		tried = tried + 1;
		SpdLogger::error(LogSystem::WEBSERVER, "Exception={}. Trying again... (tried {} times).", e.what(), tried);
		std::string message = fmt::format("{}. Trying again... (tried {} times).", e.what(), tried);
		m_game.notificationFromWebserver(message);
		m_server.reset();
		std::this_thread::sleep_for(20s);
		StartServer(tried, fallbackPortInUse);
	}
}

WebServer::WebServer(Game &game, Songs& songs)
: m_game(game), m_songs(songs)
{
	if (config["game/webserver_access"].ui() == 0) {
		SpdLogger::notice(LogSystem::WEBSERVER, "Not starting webserver.");
	} else {
		m_serverThread = std::make_shared<std::thread>([this] { StartServer(0, false); });
	}
}

WebServer::~WebServer() {
	if (m_server) {
		try {
			m_server->stop();
		} catch (const std::exception& e) {
			SpdLogger::error(LogSystem::WEBSERVER, "Error stopping webserver. Exception={}.", e.what());
		}
	}
	if (m_serverThread && m_serverThread->joinable()) {
		m_serverThread->join();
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
