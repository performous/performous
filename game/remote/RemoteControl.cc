#include "RemoteControl.hh"

#include <initializer_list>
#include <optional>
#include <unordered_map>
#include <utility>

namespace {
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
