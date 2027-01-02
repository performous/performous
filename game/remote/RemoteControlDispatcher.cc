#include "RemoteControlDispatcher.hh"

#include "RemoteControl.hh"

#include "configuration.hh"
#include "game.hh"
#include "log.hh"
#include "screen_sing.hh"
#include "screen_playlist.hh"
#include "songs.hh"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>

namespace {
	input::NavButton navigationButton(std::string const& action) {
		if (action == "up") return input::NavButton::UP;
		if (action == "down") return input::NavButton::DOWN;
		if (action == "left") return input::NavButton::LEFT;
		if (action == "right") return input::NavButton::RIGHT;
		if (action == "start") return input::NavButton::START;
		if (action == "cancel") return input::NavButton::CANCEL;
		if (action == "pause") return input::NavButton::PAUSE;
		if (action == "home") return input::NavButton::HOME;
		if (action == "end") return input::NavButton::END;
		return input::NavButton::NONE;
	}

	std::shared_ptr<Song> findSong(Songs& songs, std::string const& id) {
		for (std::size_t i = 0; i < songs.size(); ++i) {
			auto const song = songs[i];
			if (song && std::to_string(reinterpret_cast<std::uintptr_t>(song.get())) == id) return song;
		}
		return {};
	}

	void refreshPlaylistScreen(Game& game) {
		if (auto* screen = dynamic_cast<ScreenPlaylist*>(game.getScreen("Playlist"))) {
			screen->triggerSongListUpdate();
		}
	}

	nlohmann::json songSummary(Song const& song) {
		return {
			{"id", std::to_string(reinterpret_cast<std::uintptr_t>(&song))},
			{"title", song.title},
			{"artist", song.artist},
			{"language", song.language},
		};
	}

	void dispatch(Game& game, Songs& songs, RemoteCommand const& command) {
		if (command.type == RemoteCommandType::NAVIGATE) {
			input::NavEvent event;
			event.devType = input::DevType::GENERIC;
			event.button = navigationButton(command.action);
			event.time = Clock::now();
			game.controllers.pushNavEvent(event);
		} else if (command.type == RemoteCommandType::VOLUME) {
			auto const screen = game.getCurrentScreen()->getName();
			std::string const setting = screen == "Sing" || screen == "Practice"
				? "audio/music_volume"
				: "audio/preview_volume";
			if (command.action == "up") ++config[setting];
			else --config[setting];
			game.flashMessage(config[setting].getShortDesc() + ": " + config[setting].getValue());
		} else if (command.type == RemoteCommandType::PLAYBACK) {
			auto& audio = game.getAudio();
			if (command.action == "pause" && !audio.isPaused()) audio.togglePause();
			else if (command.action == "resume" && audio.isPaused()) audio.togglePause();
			else if (command.action == "abort" && game.getCurrentScreen()->getName() == "Sing") {
				game.activateScreen(config["game/autoplay"].b() ? "Songs" : "Playlist");
			}
		} else if (command.type == RemoteCommandType::SCREEN) {
			if (command.action == "intro" || command.action == "songs" || command.action == "playlist") {
				auto const screen = command.action == "intro" ? "Intro"
					: command.action == "songs" ? "Songs"
					: "Playlist";
				game.activateScreen(screen);
			}
		} else if (command.type == RemoteCommandType::SEARCH) {
			songs.setFilter(command.value);
		} else if (command.type == RemoteCommandType::SCREENSHOT) {
			game.requestScreenshot();
		} else if (command.type == RemoteCommandType::SONG) {
			auto const song = findSong(songs, command.value);
			if (!song) return;
			if (command.action == "select" || command.action == "start") {
				for (std::size_t i = 0; i < songs.size(); ++i) {
					if (songs[i] == song) {
						songs.setToTarget(static_cast<int>(i));
						break;
					}
				}
			}
			if (command.action == "queue") {
				game.getCurrentPlayList().addSong(song);
				refreshPlaylistScreen(game);
			}
			if (command.action == "start") {
				auto* screen = dynamic_cast<ScreenSing*>(game.getScreen("Sing"));
				if (screen && song->loadStatus != Song::LoadStatus::PARSERERROR) {
					screen->setSong(song);
					game.activateScreen("Sing");
				}
			}
		} else if (command.type == RemoteCommandType::PLAYLIST) {
			auto& playlist = game.getCurrentPlayList();
			if (command.action == "remove") playlist.removeSong(static_cast<unsigned>(command.index));
			else if (command.action == "shuffle") playlist.shuffle();
			else if (command.action == "clear") playlist.clear();
			refreshPlaylistScreen(game);
		}
	}
}

void updateRemoteSnapshot(RemoteControl& remote, Game& game, Songs& songs) {
	auto const screen = game.getCurrentScreen();
	auto capabilities = nlohmann::json::array();
	capabilities.push_back("navigate");
	if (screen && (screen->getName() == "Sing" || screen->getName() == "Practice")) {
		capabilities.push_back("playback");
	}
	if (screen && (screen->getName() == "Songs" || screen->getName() == "Playlist")) {
		capabilities.push_back("songs");
	}

	nlohmann::json playlist = nlohmann::json::array();
	for (auto const& song : game.getCurrentPlayList().getList()) {
		if (song) playlist.push_back(songSummary(*song));
	}

	nlohmann::json visibleSongs = nlohmann::json::array();
	auto const songLimit = std::min<std::size_t>(songs.size(), 100);
	for (std::size_t i = 0; i < songLimit; ++i) {
		auto const song = songs[i];
		if (song) visibleSongs.push_back(songSummary(*song));
	}

	remote.updateSnapshot({
		{"screen", screen ? screen->getName() : ""},
		{"capabilities", std::move(capabilities)},
		{"paused", game.getAudio().isPaused()},
		{"screenshot", {
			{"sequence", game.screenshotSequence()},
			{"path", game.lastScreenshot()},
		}},
		{"search", songs.filter()},
		{"songCount", songs.size()},
		{"songs", std::move(visibleSongs)},
		{"playlist", std::move(playlist)},
	});
}

void processRemoteCommands(RemoteControl& remote, Game& game, Songs& songs) {
	remote.process([&game, &songs](RemoteCommand const& command) {
		try {
			dispatch(game, songs, command);
		} catch (std::exception const& error) {
			SpdLogger::error(LogSystem::LOGGER, "Remote command failed: {}", error.what());
		}
	});
}
