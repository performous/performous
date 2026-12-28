#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

enum class RemoteCommandType {
	NAVIGATE,
	VOLUME,
	PLAYBACK,
	SCREEN,
	SONG,
	PLAYLIST,
	SEARCH,
	SCREENSHOT
};

struct RemoteCommand {
	RemoteCommandType type = RemoteCommandType::NAVIGATE;
	std::string action;
	std::string value;
	std::size_t index = 0;
};

struct RemoteSubmitResult {
	bool accepted = false;
	int status = 400;
	std::string message;
	std::uint64_t stateVersion = 0;
};

class RemoteControl {
public:
	RemoteSubmitResult submit(std::string const& body);
	std::uint64_t stateVersion() const;
	nlohmann::json snapshot() const;
	void updateSnapshot(nlohmann::json snapshot);
	void process(std::function<void(RemoteCommand const&)> const& handler);

private:
	static constexpr std::size_t MAX_COMMANDS = 64;
	static constexpr std::size_t MAX_BODY_SIZE = 8 * 1024;
	static constexpr std::size_t MAX_VALUE_SIZE = 512;

	mutable std::mutex m_mutex;
	std::deque<RemoteCommand> m_commands;
	nlohmann::json m_snapshot = nlohmann::json::object();
	std::uint64_t m_stateVersion = 0;
};

bool remoteRequestAllowed(
	std::string const& host,
	std::string const& origin,
	std::string const& localAddress,
	int localPort,
	std::vector<std::string> const& allowedHosts);
