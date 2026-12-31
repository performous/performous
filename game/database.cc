#include "database.hh"

#include "configuration.hh"
#include "libxml++.hh"
#include "fs.hh"
#include "i18n.hh"

#include <iostream>
#include <string>
#include <string_view>
#include <system_error>

Database::Database(fs::path const& filename): m_filename(filename) {
	load();
}

Database::~Database() {
	save();
}

namespace {
	/// Loads the entries one by one, so that a bad entry is left out instead of stopping the load:
	/// save() writes only what was loaded, so every entry after a bad one would be lost for good.
	/// @return how many entries were left out
	template <typename List> unsigned loadEach(List& list, xmlpp::NodeSet const& nodes, std::string_view what, fs::path const& filename) {
		unsigned skipped = 0;
		for (auto const& node: nodes) {
			try {
				list.load(xmlpp::NodeSet{node});
			} catch (std::exception const& e) {
				++skipped;
				SpdLogger::error(LogSystem::DATABASE, "Left out a bad {} entry at line {} of {}: {}", what, node->get_line(), filename, e.what());
			}
		}
		return skipped;
	}

	/// Keeps a copy of a database file that could not be fully loaded, because the next save writes only what was loaded.
	/// An older copy is not replaced: it may hold scores that the newer file no longer has.
	void backupBadDatabase(fs::path const& file) {
		fs::path backup = file;
		backup += ".bad";
		for (unsigned n = 1; exists(backup); ++n) {
			backup = file;
			backup += ".bad." + std::to_string(n);
		}
		std::error_code ec;
		fs::copy_file(file, backup, ec);
		if (ec)
			SpdLogger::error(LogSystem::DATABASE, "Could not save a copy of the bad database file as {} ({})", backup, ec.message());
		else
			SpdLogger::notice(LogSystem::DATABASE, "Saved a copy of the bad database file as {}", backup);
	}
}

void Database::load() {
	if (!exists(m_filename)) return;
	bool bad = false;
	try {
		xmlpp::DomParser domParser(m_filename.string());
		xmlpp::Node* nodeRoot = domParser.get_document()->get_root_node();
		unsigned skipped = 0;
		skipped += loadEach(m_players, nodeRoot->find("/performous/players/player"), "player", m_filename);
		skipped += loadEach(m_songs, nodeRoot->find("/performous/songs/song"), "song", m_filename);
		skipped += loadEach(m_hiscores, nodeRoot->find("/performous/hiscores/hiscore"), "hiscore", m_filename);
		bad = skipped > 0;
		auto const merged = m_songs.mergeDuplicates();
		for (auto const& [from, to]: merged)
			m_hiscores.moveScores(from, to);
		if (!merged.empty())
			SpdLogger::notice(LogSystem::DATABASE, "Merged {} duplicate songs and moved their hiscores (#992).", merged.size());
		SpdLogger::info(LogSystem::DATABASE, "Loaded {} players, {} songs, and {} hiscores from {}.", m_players.count(), m_songs.size(), m_hiscores.size(), m_filename);
	} catch (std::exception const& e) {
		bad = true;
		SpdLogger::error(LogSystem::DATABASE, "Error loading file={}, error={}", m_filename, e.what());
	}
	if (bad) backupBadDatabase(m_filename);
}

void Database::save() {
	try {
		create_directories(m_filename.parent_path());
		fs::path tmp = m_filename.string() + ".tmp";
		{
			xmlpp::Document doc;
			auto nodeRoot = doc.create_root_node("performous");
			m_players.save(xmlpp::add_child_element(nodeRoot, "players"));
			m_songs.save(xmlpp::add_child_element(nodeRoot, "songs"));
			m_hiscores.save(xmlpp::add_child_element(nodeRoot, "hiscores"));
			doc.write_to_file_formatted(tmp.string(), "UTF-8");
		}
		rename(tmp, m_filename);
		SpdLogger::info(LogSystem::DATABASE, "Saved {} players, {} songs, and {} hiscores to {}.", m_players.count(), m_songs.size(), m_hiscores.size(), m_filename);
	} catch (std::exception const& e) {
		SpdLogger::error(LogSystem::DATABASE, "Error saving file={}, error={}.", m_filename, e.what());
		return;
	}
}

void Database::addPlayer(std::string const& name, std::string const& picture, std::optional<PlayerId> id) {
	m_players.addPlayer(name, picture, id);
}

Players const& Database::getPlayers() const {
	return m_players;
}

namespace {
	/// The song for a log message, which may be about having no song at all.
	std::string describe(SongPtr const& s) {
		return s ? "artist=" + s->artist + ", title=" + s->title + ", file=" + s->filename.string() : "no song given";
	}
}

void Database::addSong(std::shared_ptr<Song> s) {
	m_songs.addSong(s);
}

void Database::addHiscore(std::shared_ptr<Song> s) {
	auto const maybe_playerid = m_players.currentId();
	if (!maybe_playerid) {
		// ScreenPlayers doesn't call this without a selected player, so this should not happen
		SpdLogger::error(LogSystem::DATABASE, "No player selected -- hiscore NOT written.");
		return;
	}
	auto playerid = maybe_playerid.value();
	ScoreItem const& hiscore = scores.front();
	const auto songid = m_songs.lookup(s);
	if(!songid.has_value()) {
		SpdLogger::error(LogSystem::DATABASE, "Invalid song ID for song: {}", describe(s));
		return;
	}
	unsigned short level = config["game/difficulty"].ui();
	m_hiscores.addHiscore(hiscore.score, playerid, songid.value(), level, hiscore.track);
	// Remember which player was selected for this score's source device, so it can be pre-selected next time.
	if (!hiscore.player_id.empty()) playersByDevices[hiscore.player_id] = playerid;
	SpdLogger::info(LogSystem::DATABASE, "Added new hiscore. Score={} on track={} for song id={}, on level={}", hiscore.score, hiscore.track, songid.value(), level);
}

std::optional<PlayerId> Database::rememberedPlayerForDevice(std::string const& deviceId) const {
	if (deviceId.empty()) return std::nullopt;

	auto const it = playersByDevices.find(deviceId);
	if (it == playersByDevices.end()) return std::nullopt;

	return it->second;
}

bool Database::reachedHiscore(std::shared_ptr<Song> s) const {
	unsigned score = scores.front().score;
	const auto track = scores.front().track;
	const auto songid = m_songs.lookup(s);
	if (!songid) {
		SpdLogger::error(LogSystem::DATABASE, "Invalid song ID for song: {}", describe(s));
		return false;
	}
	unsigned short level = config["game/difficulty"].ui();
	return m_hiscores.reachedHiscore(score, songid.value(), level, track);
}

float Database::celebration(std::shared_ptr<Song> s, ScoreItem const& score) const {
	const auto songid = m_songs.lookup(s);
	if (!songid) return 0.0f;
	unsigned short level = config["game/difficulty"].ui();
	return m_hiscores.celebration(score.score, songid.value(), level, score.track);
}

Hiscore::Stars Database::stars(std::shared_ptr<Song> s, ScoreItem const& score) const {
	const auto songid = m_songs.lookup(s);
	if (!songid) return Hiscore::Stars::NONE;
	unsigned short level = config["game/difficulty"].ui();
	return m_hiscores.stars(score.score, songid.value(), level, score.track);
}

std::vector<HiscoreItem> Database::queryPerSongHiscore(std::shared_ptr<Song> s, std::string const& track) const {
	auto const maybe_songid = m_songs.lookup(s);

	if (!maybe_songid) {
		return {}; // song not yet in database.
	}

	auto const songid = maybe_songid.value();

	return m_hiscores.queryHiscore(std::nullopt, songid, track, std::nullopt);
}

bool Database::hasHiscore(Song const& s) const {
	try {
		return m_hiscores.hasHiscore(m_songs.lookup(s).value());
	} catch (const std::exception&) {
		return false;
	}
}

unsigned Database::getHiscore(Song const& s) const {
	try {
		const auto songid = m_songs.lookup(s);
		return m_hiscores.getHiscore(songid.value());
	} catch (const std::exception&) {
		return 0;
	}
}

unsigned Database::getHiscore(SongPtr const& s) const {
	try {
		auto const songid = m_songs.getSongId(s);

		return m_hiscores.getHiscore(songid);
	} catch (const std::exception& e) {
		SpdLogger::error(LogSystem::DATABASE, "Invalid song ID for song: {}, error={}", describe(s), e.what());
		throw;
	}
}

std::vector<HiscoreItem> Database::getHiscores(SongPtr const& s) const {
	try {
		auto const songid = m_songs.getSongId(s);

		return m_hiscores.getHiscores(songid);
	} catch (const std::exception& e) {
		SpdLogger::error(LogSystem::DATABASE, "Invalid song ID for song: {}, error={}", describe(s), e.what());
		throw;
	}
}
