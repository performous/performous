#include "RemoteControlServer.hh"

#ifdef USE_WEBSERVER

#include "RemoteControl.hh"

#include "configuration.hh"
#include "fs.hh"
#include "log.hh"

#undef CPPHTTPLIB_USE_CERTS_FROM_MACOSX_KEYCHAIN
#undef CPPHTTPLIB_USE_NON_BLOCKING_GETADDRINFO
#include <httplib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <exception>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

namespace {
	using Clock = std::chrono::steady_clock;

	std::string remoteMimeType(std::string const& name) {
		if (name.ends_with(".html")) return "text/html";
		if (name.ends_with(".js")) return "text/javascript";
		if (name.ends_with(".css")) return "text/css";
		if (name.ends_with(".svg")) return "image/svg+xml";
		return "application/octet-stream";
	}

	void jsonResponse(httplib::Response& response, int status, nlohmann::json const& body) {
		response.status = status;
		response.set_content(body.dump(), "application/json");
		response.set_header("Cache-Control", "no-store");
		response.set_header("X-Content-Type-Options", "nosniff");
	}

}

struct RemoteControlServer::Impl {
	explicit Impl(RemoteControl& remote)
		: m_remote(remote) {
		auto const access = config["game/remote_control_access"].ui();
		if (access == 0) return;

		m_host = access == 1 ? "127.0.0.1" : "0.0.0.0";
		m_port = static_cast<int>(config["game/remote_control_port"].ui());
		m_allowedHosts = config["game/remote_control_allowed_hosts"].sl();
		setupRoutes();
		if (!bind()) return;
		m_thread = std::thread([this] { m_server.listen_after_bind(); });
		for (int attempt = 0; attempt < 100 && !m_server.is_running(); ++attempt) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	~Impl() {
		m_stopping = true;
		if (m_server.is_running()) m_server.stop();
		if (m_thread.joinable()) m_thread.join();
	}

	void setupRoutes() {
		m_server.set_pre_routing_handler([this](httplib::Request const& request, httplib::Response& response) {
			auto const localPort = request.local_port > 0 ? request.local_port : m_port;
			if (!remoteRequestAllowed(
					request.get_header_value("Host"),
					request.get_header_value("Origin"),
					request.local_addr,
					localPort,
					m_allowedHosts)) {
				jsonResponse(response, 403, {{"ok", false}, {"error", "Host or origin is not allowed"}});
				return httplib::Server::HandlerResponse::Handled;
			}
			return httplib::Server::HandlerResponse::Unhandled;
		});
		m_server.Get("/remote/v1/status", [this](httplib::Request const&, httplib::Response& response) {
			jsonResponse(response, 200, m_remote.snapshot());
		});
		m_server.Get("/remote/v1/capabilities", [this](httplib::Request const&, httplib::Response& response) {
			auto const snapshot = m_remote.snapshot();
			jsonResponse(response, 200, {
				{"stateVersion", snapshot.value("stateVersion", 0U)},
				{"capabilities", snapshot.value("capabilities", nlohmann::json::array())},
			});
		});
		m_server.Post("/remote/v1/command", [this](httplib::Request const& request, httplib::Response& response) {
			auto const contentType = request.get_header_value("Content-Type");
			if (!contentType.starts_with("application/json")) {
				jsonResponse(response, 415, {{"ok", false}, {"error", "Content-Type must be application/json"}});
				return;
			}
			if (!acceptRequest(request.remote_addr)) {
				jsonResponse(response, 429, {{"ok", false}, {"error", "Too many requests"}});
				return;
			}
			auto const result = m_remote.submit(request.body);
			jsonResponse(response, result.status, {
				{"ok", result.accepted},
				{"message", result.message},
				{"stateVersion", result.stateVersion},
			});
		});
		m_server.Get(R"(/remote/.*)", [](httplib::Request const& request, httplib::Response& response) {
			auto fileName = request.path.substr(std::string("/remote/").size());
			if (fileName.empty() || fileName.find("..") != std::string::npos
				|| fileName.find('/') != std::string::npos) {
				response.status = 404;
				return;
			}
			sendAsset(fileName, response);
		});
		m_server.Get("/", [](httplib::Request const&, httplib::Response& response) {
			sendAsset("index.html", response);
		});
	}

	static void sendAsset(std::string const& fileName, httplib::Response& response) {
		try {
			std::ifstream stream(findFile("remote/" + fileName), std::ios::binary);
			if (!stream) {
				response.status = 404;
				return;
			}
			std::ostringstream content;
			content << stream.rdbuf();
			response.set_content(content.str(), remoteMimeType(fileName).c_str());
			response.set_header("Content-Security-Policy", "default-src 'self'");
			response.set_header("Referrer-Policy", "no-referrer");
			response.set_header("X-Content-Type-Options", "nosniff");
		} catch (std::exception const& error) {
			SpdLogger::error(LogSystem::WEBSERVER, "Remote asset {} failed: {}", fileName, error.what());
			response.status = 404;
		}
	}

	bool acceptRequest(std::string const& address) {
		auto const now = Clock::now();
		std::lock_guard<std::mutex> lock(m_rateMutex);
		auto& requests = m_requests[address];
		while (!requests.empty() && now - requests.front() > std::chrono::seconds(1)) requests.pop_front();
		if (requests.size() >= 30) return false;
		requests.push_back(now);
		return true;
	}

	bool bind() {
		if (m_stopping) return false;
		int const fallbackPort = static_cast<int>(config["game/remote_control_fallback_port"].ui());
		if (m_server.bind_to_port(m_host.c_str(), m_port)) {
			SpdLogger::notice(LogSystem::WEBSERVER, "Remote control listening on {}:{}", m_host, m_port);
		} else if (!m_stopping && m_server.bind_to_port(m_host.c_str(), fallbackPort)) {
			m_port = fallbackPort;
			SpdLogger::notice(LogSystem::WEBSERVER, "Remote control listening on fallback {}:{}", m_host, m_port);
		} else {
			if (!m_stopping) {
				SpdLogger::error(LogSystem::WEBSERVER, "Remote control could not bind to ports {} or {}", m_port, fallbackPort);
			}
			return false;
		}
		return true;
	}

	RemoteControl& m_remote;
	httplib::Server m_server;
	std::thread m_thread;
	std::atomic<bool> m_stopping{false};
	std::mutex m_rateMutex;
	std::unordered_map<std::string, std::deque<Clock::time_point>> m_requests;
	std::string m_host;
	int m_port = 0;
	std::vector<std::string> m_allowedHosts;
};

RemoteControlServer::RemoteControlServer(RemoteControl& remote)
	: m_impl(std::make_unique<Impl>(remote)) {}

RemoteControlServer::~RemoteControlServer() = default;

bool RemoteControlServer::enabled() {
	return true;
}

#endif
