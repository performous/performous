#include "gamereport.hh"

#include "config.hh"
#include "game.hh"
#include "gamerecorder.hh"
#include "i18n.hh"
#include "log.hh"
#include "platform.hh"

#include <nlohmann/json.hpp>

#include <exception>
#include <string>

nlohmann::json gameReportBase(fs::path const& notesFile) {
	auto os = []() -> std::string {
		switch (Platform::currentOS()) {
			case Platform::HostOS::OS_WIN: return "windows";
			case Platform::HostOS::OS_LINUX: return "linux";
			case Platform::HostOS::OS_MAC: return "macos";
			case Platform::HostOS::OS_BSD: return "bsd";
			default: return "unix";
		}
	};
	return {
		{"format", "performous-game-report"},
		{"formatVersion", 1},
		{"performous", VERSION},
		{"environment", {{"os", os()}}},
		{"song", {{"fingerprint", songFingerprint(notesFile)}, {"format", notesFile.extension().string()}}},
	};
}

void writeGameReport(Game& game, nlohmann::json const& report) {
	try {
		fs::path file = saveGameReport(report);
		game.flashMessage(_("Saved for a bug report:") + std::string("\n") + file.filename().string());
	} catch (std::exception const& e) {
		SpdLogger::error(LogSystem::LOGGER, "Cannot save the game report: {}", e.what());
		game.flashMessage(_("Could not save the game for a bug report"));
	}
}
