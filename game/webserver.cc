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

namespace {
	/// Picks an address to show from those of the network interfaces: the first one, but a self-assigned one
	/// (169.254.x.x) only if there is nothing else.
	class AddressChoice {
	  public:
		void add(sockaddr const* address) {
			if (!address || address->sa_family != AF_INET) return;  // The webserver listens on IPv4
			auto const ip = boost::asio::ip::address_v4(ntohl(reinterpret_cast<sockaddr_in const*>(address)->sin_addr.s_addr));
			if (ip.is_loopback() || ip.is_unspecified()) return;
			bool const selfAssigned = (ip.to_uint() >> 16) == 0xA9FE;
			auto& choice = selfAssigned ? m_selfAssigned : m_normal;
			if (choice.empty()) choice = ip.to_string();
		}
		std::string get() const { return m_normal.empty() ? m_selfAssigned : m_normal; }

	  private:
		std::string m_normal;
		std::string m_selfAssigned;
	};

	/// The IPv4 address of a network interface that is up, empty if there is none. Leaves out loopback and
	/// point-to-point interfaces (VPNs), where no phone would be.
	std::string interfaceAddress() {
		AddressChoice choice;
#ifdef _WIN32
		ULONG const flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
		ULONG size = 16 * 1024;
		std::vector<IP_ADAPTER_ADDRESSES> buffer;
		ULONG result = ERROR_BUFFER_OVERFLOW;
		for (int i = 0; i < 3 && result == ERROR_BUFFER_OVERFLOW; ++i) {  // It sets size to what it needs
			buffer.resize(size / sizeof(IP_ADAPTER_ADDRESSES) + 1);
			result = GetAdaptersAddresses(AF_INET, flags, nullptr, buffer.data(), &size);
		}
		if (result != NO_ERROR) return {};
		for (auto const* adapter = buffer.data(); adapter; adapter = adapter->Next) {
			if (adapter->OperStatus != IfOperStatusUp) continue;
			if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || adapter->IfType == IF_TYPE_PPP || adapter->IfType == IF_TYPE_TUNNEL) continue;
			for (auto const* unicast = adapter->FirstUnicastAddress; unicast; unicast = unicast->Next) choice.add(unicast->Address.lpSockaddr);
		}
#else
		ifaddrs* list = nullptr;
		if (getifaddrs(&list) != 0) return {};
		for (auto const* entry = list; entry; entry = entry->ifa_next) {
			bool const up = (entry->ifa_flags & IFF_UP) && (entry->ifa_flags & IFF_RUNNING);
			if (!up || (entry->ifa_flags & IFF_LOOPBACK) || (entry->ifa_flags & IFF_POINTOPOINT)) continue;
			choice.add(entry->ifa_addr);
		}
		freeifaddrs(list);
#endif
		return choice.get();
	}
}

void WebServer::StartServer(int tried, bool fallbackPortInUse) {
	if(tried > 2) {
		if(fallbackPortInUse == false) {
			SpdLogger::error(LogSystem::WEBSERVER, "Couldn't start webserver after 3 tries. Will now try fallback port.");
			// not changing this message for now because it's potentially translatable. 
			m_game.notificationFromWebserver("Couldn't start webserver tried 3 times. Trying fallback port...");
			StartServer(0, true);
			return;
		}
		SpdLogger::error(LogSystem::WEBSERVER, "Couldn't start webserver after 3 tries, using the normal and fallback ports.");
		m_game.notificationFromWebserver("Couldn't start webserver.");
		if(m_server) {
			m_server->close().wait();
		}
	}

	std::string portToUse = fallbackPortInUse ? std::to_string(config["game/webserver_fallback_port"].ui()) : std::to_string(config["game/webserver_port"].ui());
	std::string addr("");
	bool const localOnly = config["game/webserver_access"].ui() == 1;
	if(localOnly) {
		addr = "http://127.0.0.1:" + portToUse;
		SpdLogger::notice(LogSystem::WEBSERVER, "Starting local server on IP={}", addr);
	} else {
		if (Platform::currentOS() == Platform::HostOS::OS_WIN)
		{
			addr = "http://+:" + portToUse; // Allow Windows to accept all connections. Needs admin privileges though.
		}
		else 
		{
			addr = "http://0.0.0.0:" + portToUse;
		}
		SpdLogger::notice(LogSystem::WEBSERVER, "Starting public server on IP={}", addr);
	}

	try {
		m_server = std::shared_ptr<RequestHandler>(new RequestHandler(m_game, addr, m_songs));
		m_server->open().wait();
		// Without an address on the network, or when not listening there, only this computer can connect
		// (127.0.0.1, not localhost: Windows may reject requests for a host other than the one in addr)
		std::string const ip = localOnly ? std::string() : getIPaddr();
		bool const reachable = !ip.empty();
		m_game.notificationFromWebserver("http://" + (reachable ? ip : "127.0.0.1") + ":" + portToUse, reachable);
	} catch (std::exception& e) {
		tried = tried + 1;
		SpdLogger::error(LogSystem::WEBSERVER, "Exception={}. Trying again... (tried {} times).", e.what(), tried);
		std::string message = fmt::format("{}. Trying again... (tried {} times).", e.what(), tried);
		m_game.notificationFromWebserver(message);
		std::this_thread::sleep_for(20s);
		StartServer(tried, fallbackPortInUse);
	}
}

WebServer::WebServer(Game &game, Songs& songs)
: m_game(game), m_songs(songs)
{
	if(config["game/webserver_access"].ui() == 0) {
		SpdLogger::notice(LogSystem::WEBSERVER, "Not starting webserver.");
	} else {
		m_serverThread = std::make_unique<std::thread>([this] { StartServer(0, false); });
	}
}

WebServer::~WebServer() {
	if( m_server ) {
            try {
		m_server->close().wait();
		m_serverThread->join();
            } catch (const pplx::invalid_operation &e) {
            	SpdLogger::error(LogSystem::WEBSERVER, "Error stopping webserver. Exception={}.", e.what());
            }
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
