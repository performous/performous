#pragma once

#include "fs.hh"

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

class Song;

/// The song cache, songcache.json in the cache folder: the parsed header of every song the last scan found, so that a
/// start does not need to parse the songs that have not changed since (see Song::cacheIsCurrent).
namespace SongCache {
	/// Format version of the cache file; a cache with any other version is discarded and every song is parsed again.
	/// Bump it whenever Song::toCacheJson or Song(json) change, and whenever a parser change alters what it leaves in a
	/// song's header (e.g. a parser fix): otherwise songs cached by the old code keep their old header.
	/// Version 1 was the unversioned array that older versions write to songs.json.
	constexpr int FORMAT_VERSION = 3;

	/// A file that looked like a song file (e.g. any *.txt) but that the parser rejected: skipped until it changes,
	/// rather than read and rejected again on every start.
	struct Failure {
		std::int64_t mtime = 0;  ///< Of the file, before it was parsed
		std::int64_t folderMtime = 0;  ///< Of its folder: e.g. an INI song's MIDI file may since have been added
		std::string error;  ///< Why it was rejected, for the log
		bool isCurrent(fs::path const& file) const;  ///< True if the file and its folder are unchanged since
		nlohmann::json toJson(fs::path const& file) const;
	};

	using Entries = std::unordered_map<fs::path, std::shared_ptr<Song>, FsPathHash>;  ///< By song file
	using Failures = std::unordered_map<fs::path, Failure, FsPathHash>;  ///< By file

	struct Contents {
		Entries songs;
		Failures failures;
	};

	/// Read the cache file. Empty if it is missing, unreadable or from another version; entries that cannot be read are skipped.
	Contents load(fs::path const& file);
	/// Write the cache file from song entries (Song::toCacheJson) and failure entries (Failure::toJson); the old file is
	/// replaced only once the new one is written.
	void save(fs::path const& file, nlohmann::json songs, nlohmann::json failures);
}
