#include "songcache.hh"

#include "json.hh"
#include "log.hh"
#include "song.hh"

#include <exception>
#include <system_error>

namespace SongCache {

Entries load(fs::path const& file) {
	Entries entries;
	std::error_code ec;
	if (!fs::exists(file, ec)) return entries;  // First start, or the cache was cleared
	auto const json = readJSON(file);
	auto const version = json.is_object() ? json.find("version") : json.end();
	if (version == json.end() || !version->is_number_integer() || version->get<int>() != FORMAT_VERSION) {
		SpdLogger::notice(LogSystem::SONGCACHE, "Song cache file={} is from another version of Performous, discarding it.", file);
		return entries;
	}
	auto const songs = json.find("songs");
	if (songs == json.end() || !songs->is_array()) return entries;
	for (auto const& entry: *songs) {
		// One bad entry must not cost the others, nor escape the song loader thread
		try {
			auto song = std::make_shared<Song>(entry);
			if (song->filename.empty()) continue;
			auto const filename = song->filename;
			entries[filename] = std::move(song);
		} catch (std::exception const& e) {
			SpdLogger::warn(LogSystem::SONGCACHE, "Skipping unreadable entry in song cache file={}, exception={}", file, e.what());
		}
	}
	return entries;
}

void save(fs::path const& file, nlohmann::json songs) {
	auto json = nlohmann::json::object();
	json["version"] = FORMAT_VERSION;
	json["songs"] = std::move(songs);
	writeJSON(json, file);
}

}
