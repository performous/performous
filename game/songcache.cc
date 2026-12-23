#include "songcache.hh"

#include "json.hh"
#include "log.hh"
#include "song.hh"

#include <exception>
#include <system_error>

namespace {
	/// The start of a cache entry, to recognise it by in the log
	std::string describe(nlohmann::json const& entry) { return entry.dump(-1, ' ', true, nlohmann::json::error_handler_t::replace).substr(0, 300); }
}

namespace SongCache {

bool Failure::isCurrent(fs::path const& file) const {
	return mtime != 0 && mtime == lastWriteTime(file) && folderMtime == lastWriteTime(file.parent_path());
}

nlohmann::json Failure::toJson(fs::path const& file) const {
	return {{"file", toUtf8(file)}, {"mtime", mtime}, {"folderMtime", folderMtime}, {"error", error}};
}

Contents load(fs::path const& file) {
	Contents contents;
	std::error_code ec;
	if (!fs::exists(file, ec)) return contents;  // First start, or the cache was cleared
	auto const json = readJSON(file);
	auto const version = json.is_object() ? json.find("version") : json.end();
	if (version == json.end() || !version->is_number_integer() || version->get<int>() != FORMAT_VERSION) {
		SpdLogger::notice(LogSystem::SONGCACHE, "Song cache file={} is from another version of Performous, discarding it.", file);
		return contents;
	}
	// One bad entry must not cost the others, nor escape the song loader thread
	if (auto const songs = json.find("songs"); songs != json.end() && songs->is_array()) {
		for (auto const& entry: *songs) {
			try {
				auto song = std::make_shared<Song>(entry);
				if (song->filename.empty()) continue;
				auto const filename = song->filename;
				contents.songs[filename] = std::move(song);
			} catch (std::exception const& e) {
				SpdLogger::warn(LogSystem::SONGCACHE, "Skipping unreadable entry in song cache file={}, exception={}, entry={}", file, e.what(), describe(entry));
			}
		}
	}
	if (auto const failures = json.find("failures"); failures != json.end() && failures->is_array()) {
		for (auto const& entry: *failures) {
			try {
				auto const failedFile = fromUtf8(entry.at("file").get<std::string>());
				contents.failures[failedFile] = Failure{entry.at("mtime").get<std::int64_t>(), entry.at("folderMtime").get<std::int64_t>(), entry.value("error", "")};
			} catch (std::exception const& e) {
				SpdLogger::warn(LogSystem::SONGCACHE, "Skipping unreadable entry in song cache file={}, exception={}, entry={}", file, e.what(), describe(entry));
			}
		}
	}
	return contents;
}

void save(fs::path const& file, nlohmann::json songs, nlohmann::json failures) {
	auto json = nlohmann::json::object();
	json["version"] = FORMAT_VERSION;
	json["songs"] = std::move(songs);
	json["failures"] = std::move(failures);
	writeJSON(json, file);
}

}
