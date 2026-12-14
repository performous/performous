#pragma once

#include "fs.hh"

#include <nlohmann/json_fwd.hpp>

#include <memory>
#include <unordered_map>

class Song;

/// The song cache, songcache.json in the cache folder: the parsed header of every song the last scan found, so that a
/// start does not need to parse the songs that have not changed since (see Song::cacheIsCurrent).
namespace SongCache {
	/// Format version of the cache file; a cache with any other version is discarded and every song is parsed again.
	/// Bump it whenever Song::toCacheJson or Song(json) change, and whenever a parser change alters what it leaves in a
	/// song's header (e.g. a parser fix): otherwise songs cached by the old code keep their old header.
	/// Version 1 was the unversioned array that older versions write to songs.json.
	constexpr int FORMAT_VERSION = 2;

	using Entries = std::unordered_map<fs::path, std::shared_ptr<Song>, FsPathHash>;  ///< By song file

	/// Read the cache file. Empty if it is missing, unreadable or from another version; entries that cannot be read are skipped.
	Entries load(fs::path const& file);
	/// Write the cache file from cache entries (Song::toCacheJson); the old file is replaced only once the new one is written.
	void save(fs::path const& file, nlohmann::json songs);
}
