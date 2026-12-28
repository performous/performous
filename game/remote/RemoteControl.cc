#include "RemoteControl.hh"

#include <initializer_list>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace {
	struct Authority {
		std::string host;
		int port = -1;
	};

	std::string normalizeHost(std::string host) {
		if (host.empty() || host.back() == '.') return {};
		std::transform(host.begin(), host.end(), host.begin(), [](unsigned char character) {
			return static_cast<char>(std::tolower(character));
		});
		return host;
	}

	std::optional<int> parsePort(std::string_view value) {
		if (value.empty() || value.size() > 5) return std::nullopt;
		int result = 0;
		auto const [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
		if (error != std::errc() || end != value.data() + value.size() || result < 1 || result > 65535) {
			return std::nullopt;
		}
		return result;
	}

	std::optional<Authority> parseAuthority(std::string_view value) {
		if (value.empty() || value.find_first_of(" \t\r\n/@?#") != std::string_view::npos) return std::nullopt;
		std::string host;
		int port = -1;
		if (value.front() == '[') {
			auto const close = value.find(']');
			if (close == std::string_view::npos) return std::nullopt;
			host.assign(value.substr(1, close - 1));
			auto const suffix = value.substr(close + 1);
			if (!suffix.empty()) {
				if (suffix.front() != ':') return std::nullopt;
				auto const parsedPort = parsePort(suffix.substr(1));
				if (!parsedPort) return std::nullopt;
				port = *parsedPort;
			}
		} else {
			auto const colon = value.rfind(':');
			if (colon == std::string_view::npos) {
				host.assign(value);
			} else {
				if (value.find(':') != colon) return std::nullopt;
				host.assign(value.substr(0, colon));
				auto const parsedPort = parsePort(value.substr(colon + 1));
				if (!parsedPort) return std::nullopt;
				port = *parsedPort;
			}
		}
		host = normalizeHost(std::move(host));
		if (host.empty()) return std::nullopt;
		return Authority{std::move(host), port};
	}

	std::optional<Authority> parseOrigin(std::string_view origin) {
		constexpr std::string_view prefix = "http://";
		if (!origin.starts_with(prefix)) return std::nullopt;
		return parseAuthority(origin.substr(prefix.size()));
	}

	bool isIpv4Literal(std::string const& host) {
		std::size_t components = 0;
		std::size_t position = 0;
		while (position <= host.size()) {
			auto const dot = host.find('.', position);
			auto const end = dot == std::string::npos ? host.size() : dot;
			if (end == position || end - position > 3) return false;
			int value = 0;
			for (std::size_t i = position; i < end; ++i) {
				if (!std::isdigit(static_cast<unsigned char>(host[i]))) return false;
				value = value * 10 + (host[i] - '0');
			}
			if (value > 255) return false;
			++components;
			if (dot == std::string::npos) break;
			position = dot + 1;
		}
		return components == 4;
	}

	bool isIpLiteral(std::string const& host) {
		return isIpv4Literal(host) || (!host.empty() && host.find(':') != std::string::npos);
	}

	std::optional<RemoteCommandType> commandType(std::string const& value) {
		static std::unordered_map<std::string, RemoteCommandType> const types {
			{"navigate", RemoteCommandType::NAVIGATE},
			{"volume", RemoteCommandType::VOLUME},
			{"playback", RemoteCommandType::PLAYBACK},
			{"screen", RemoteCommandType::SCREEN},
			{"song", RemoteCommandType::SONG},
			{"playlist", RemoteCommandType::PLAYLIST},
			{"search", RemoteCommandType::SEARCH},
			{"screenshot", RemoteCommandType::SCREENSHOT},
		};
		auto const it = types.find(value);
		if (it == types.end()) return std::nullopt;
		return it->second;
	}

	bool oneOf(std::string const& value, std::initializer_list<char const*> allowed) {
		for (auto const* candidate : allowed) {
			if (value == candidate) return true;
		}
		return false;
	}

	RemoteSubmitResult reject(int status, std::string message, std::uint64_t version) {
		return RemoteSubmitResult{false, status, std::move(message), version};
	}
}

RemoteSubmitResult RemoteControl::submit(std::string const& body) {
	std::lock_guard<std::mutex> lock(m_mutex);
	auto const version = m_stateVersion;
	if (body.size() > MAX_BODY_SIZE) return reject(413, "Request body is too large", version);

	nlohmann::json request;
	try {
		request = nlohmann::json::parse(body);
	} catch (nlohmann::json::exception const&) {
		return reject(400, "Malformed JSON", version);
	}
	if (!request.is_object()) return reject(400, "Expected a JSON object", version);

	auto expectedVersion = version;
	if (request.contains("stateVersion")) {
		if (!request["stateVersion"].is_number_unsigned()) {
			return reject(400, "stateVersion must be an unsigned integer", version);
		}
		expectedVersion = request["stateVersion"].get<std::uint64_t>();
		if (expectedVersion != version) {
			return reject(409, "State changed; retry with the current version", version);
		}
	}

	if (!request.contains("type") || !request["type"].is_string()) {
		return reject(400, "type is required", version);
	}
	auto const type = commandType(request["type"].get<std::string>());
	if (!type) return reject(400, "Unknown command type", version);

	RemoteCommand command;
	command.type = *type;
	if (request.contains("action") && !request["action"].is_string()) {
		return reject(400, "action must be a string", version);
	}
	if (request.contains("value") && !request["value"].is_string()) {
		return reject(400, "value must be a string", version);
	}
	command.action = request.value("action", std::string());
	command.value = request.value("value", std::string());
	if (command.action.size() > MAX_VALUE_SIZE || command.value.size() > MAX_VALUE_SIZE) {
		return reject(400, "Command field is too long", version);
	}

	switch (command.type) {
		case RemoteCommandType::NAVIGATE:
			if (!oneOf(command.action, {"up", "down", "left", "right", "start", "cancel", "pause", "home", "end"})) {
				return reject(400, "Unknown navigation action", version);
			}
			break;
		case RemoteCommandType::VOLUME:
			if (!oneOf(command.action, {"up", "down"})) return reject(400, "Unknown volume action", version);
			break;
		case RemoteCommandType::PLAYBACK:
			if (!oneOf(command.action, {"pause", "resume", "abort"})) return reject(400, "Unknown playback action", version);
			break;
		case RemoteCommandType::SCREEN:
			if (!oneOf(command.action, {"intro", "songs", "playlist"})) return reject(400, "Unknown screen", version);
			break;
		case RemoteCommandType::SONG:
			if (!oneOf(command.action, {"select", "queue", "start"})) return reject(400, "Unknown song action", version);
			if (command.value.empty()) return reject(400, "song id is required", version);
			break;
		case RemoteCommandType::PLAYLIST:
			if (!oneOf(command.action, {"remove", "shuffle", "clear"})) return reject(400, "Unknown playlist action", version);
			if (command.action == "remove") {
				if (!request.contains("index") || !request["index"].is_number_unsigned()) {
					return reject(400, "index is required", version);
				}
				command.index = request["index"].get<std::size_t>();
			}
			break;
		case RemoteCommandType::SEARCH:
			break;
		case RemoteCommandType::SCREENSHOT:
			if (command.action != "capture") return reject(400, "Unknown screenshot action", version);
			break;
	}

	if (m_commands.size() >= MAX_COMMANDS) return reject(429, "Command queue is full", version);
	m_commands.push_back(std::move(command));
	return RemoteSubmitResult{true, 202, "Accepted", version};
}

std::uint64_t RemoteControl::stateVersion() const {
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_stateVersion;
}

nlohmann::json RemoteControl::snapshot() const {
	std::lock_guard<std::mutex> lock(m_mutex);
	auto snapshot = m_snapshot;
	snapshot["stateVersion"] = m_stateVersion;
	return snapshot;
}

void RemoteControl::updateSnapshot(nlohmann::json snapshot) {
	std::lock_guard<std::mutex> lock(m_mutex);
	snapshot.erase("stateVersion");
	if (m_snapshot == snapshot) return;
	m_snapshot = std::move(snapshot);
	++m_stateVersion;
}

void RemoteControl::process(std::function<void(RemoteCommand const&)> const& handler) {
	std::deque<RemoteCommand> commands;
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		commands.swap(m_commands);
	}
	for (auto const& command : commands) handler(command);
}

bool remoteRequestAllowed(
	std::string const& host,
	std::string const& origin,
	std::string const& bindAddress,
	int localPort,
	std::vector<std::string> const& allowedHosts) {
	auto const hostAuthority = parseAuthority(host);
	if (!hostAuthority) return false;
	auto const expectedPort = localPort > 0 ? localPort : -1;
	if (expectedPort < 1 || hostAuthority->port != expectedPort) return false;

	auto const bindHost = normalizeHost(bindAddress);
	bool const numericHostMatchesBind = bindHost == "0.0.0.0"
		? isIpLiteral(hostAuthority->host)
		: bindHost == "127.0.0.1"
			? hostAuthority->host == "127.0.0.1" || hostAuthority->host == "localhost"
			: bindHost == hostAuthority->host;
	bool const isAllowedHost = numericHostMatchesBind
		|| hostAuthority->host == "localhost"
		|| std::any_of(allowedHosts.begin(), allowedHosts.end(), [&hostAuthority](std::string configuredHost) {
			return normalizeHost(std::move(configuredHost)) == hostAuthority->host;
		});
	if (!isAllowedHost) return false;

	if (origin.empty()) return true;
	auto const originAuthority = parseOrigin(origin);
	return originAuthority
		&& originAuthority->host == hostAuthority->host
		&& (originAuthority->port == -1 ? 80 : originAuthority->port) == hostAuthority->port;
}
