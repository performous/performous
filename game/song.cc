#include "song.hh"

#include "json.hh"
#include "log.hh"
#include "songparserfactory.hh"
#include "unicode.hh"
#include "util.hh"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace {
	/// Paths are stored as UTF-8 so that they survive the round trip on every platform (path::string() is lossy on Windows)
	fs::path jsonPath(nlohmann::json const& json, char const* key) { return fromUtf8(getJsonEntry<std::string>(json, key).value_or("")); }
	nlohmann::json const& jsonArray(nlohmann::json const& json, char const* key) {
		static nlohmann::json const empty = nlohmann::json::array();
		auto it = json.find(key);
		return (it != json.end() && it->is_array()) ? *it : empty;
	}
}

// Song::toCacheJson writes what this reads back. Any change to the two, or to what a parser leaves in a song's header,
// needs SongCache::FORMAT_VERSION bumped, or songs cached by the old code keep their old header.
Song::Song(nlohmann::json const& song)
: dummyVocal(TrackName::VOCAL_LEAD), randomIdx(random<decltype(randomIdx)>(0)) {
	path = jsonPath(song, "txtFileFolder");
	filename = jsonPath(song, "txtFile");
	mtime = getJsonEntry<std::int64_t>(song, "mtime").value_or(0);
	folderMtime = getJsonEntry<std::int64_t>(song, "folderMtime").value_or(0);
	filesMtime = getJsonEntry<std::int64_t>(song, "filesMtime").value_or(0);
	auto const cachedType = getJsonEntry<int>(song, "type").value_or(0);
	if (cachedType >= static_cast<int>(Type::NONE) && cachedType <= static_cast<int>(Type::SM)) type = static_cast<Type>(cachedType);
	artist = getJsonEntry<std::string>(song, "artist").value_or("");
	title = getJsonEntry<std::string>(song, "title").value_or("");
	language = getJsonEntry<std::string>(song, "language").value_or("");
	tags = getJsonEntry<std::string>(song, "tags").value_or("");
	version = getJsonEntry<std::string>(song, "version").value_or("");
	edition = getJsonEntry<std::string>(song, "edition").value_or("");
	creator = getJsonEntry<std::string>(song, "creator").value_or("");
	providedBy = getJsonEntry<std::string>(song, "providedBy").value_or("");
	comment = getJsonEntry<std::string>(song, "comment").value_or("");
	genre = getJsonEntry<std::string>(song, "genre").value_or("");
	cover = jsonPath(song, "cover");
	background = jsonPath(song, "background");
	video = jsonPath(song, "videoFile");
	midifilename = jsonPath(song, "midiFile");
	videoGap = getJsonEntry<double>(song, "videoGap").value_or(0.0);
	start = getJsonEntry<double>(song, "start").value_or(0.0);
	end = getJsonEntry<double>(song, "end").value_or(0.0);
	year = getJsonEntry<int>(song, "year").value_or(0);
	preview_start = getJsonEntry<double>(song, "previewStart").value_or(getNaN());  // NaN: not set, getPreviewStart() picks a default
	if (auto it = song.find("music"); it != song.end() && it->is_object()) {
		for (auto const& [track, file]: it->items()) music[track] = fromUtf8(file.get<std::string>());
	}

	// Never load loadStatus as:
	// FULL - As that is only true after it has been fully parsed. A song loaded
	//        from cache only ever has the header information at best and should
	//        not be considered fully parsed
	// NONE - As it causes song endTime to be NaN
	auto const cached = getJsonEntry<LoadStatus>(song, "loadStatus").value_or(LoadStatus::HEADER);
	loadStatus = (cached == LoadStatus::PARSERERROR) ? LoadStatus::PARSERERROR : LoadStatus::HEADER;

	// The tracks as the header pass left them: their ids and names matter, as the XML parser's notes pass fills these
	// tracks instead of making its own, and the track selector shows their names.
	for (auto const& track: jsonArray(song, "vocalTracks")) {
		insertVocalTrack(track.at("id").get<std::string>(), VocalTrack(track.at("name").get<std::string>()));
	}
	for (auto const& name: jsonArray(song, "instrumentTracks")) {
		instrumentTracks.emplace(name.get<std::string>(), InstrumentTrack(name.get<std::string>()));
	}
	for (auto const& name: jsonArray(song, "danceTracks")) {
		danceTracks.emplace(name.get<std::string>(), DanceDifficultyMap());
	}
	if (song.contains("bpm")) {
		m_bpms.push_back(BPM(getJsonEntry<double>(song, "bpmBegin").value_or(0.0), 0, song.at("bpm").get<float>()));
	}
	collateUpdate();
}

nlohmann::json Song::toCacheJson() const {
	auto json = nlohmann::json::object();
	auto putString = [&json](char const* key, std::string const& value) { if (!value.empty()) json[key] = value; };
	auto putPath = [&json](char const* key, fs::path const& value) { if (!value.empty()) json[key] = toUtf8(value); };
	auto putNumber = [&json](char const* key, double value) { if (std::isfinite(value)) json[key] = value; };  // JSON has no NaN

	putPath("txtFileFolder", path);
	putPath("txtFile", filename);
	json["mtime"] = mtime;
	json["folderMtime"] = folderMtime;
	if (filesMtime != 0) json["filesMtime"] = filesMtime;
	json["type"] = static_cast<int>(type);
	putString("title", title);
	putString("artist", artist);
	putString("edition", edition);
	putString("tags", tags);
	putString("version", version);
	if (year != 0) json["year"] = year;
	putString("language", language);
	putString("creator", creator);
	putString("providedBy", providedBy);
	putString("comment", comment);
	putString("genre", genre);
	putPath("cover", cover);
	putPath("background", background);
	putPath("videoFile", video);
	putPath("midiFile", midifilename);
	putNumber("start", start);
	putNumber("end", end);
	putNumber("videoGap", videoGap);
	putNumber("previewStart", preview_start);
	auto files = nlohmann::json::object();
	for (auto const& [track, file]: music) {
		if (!file.empty()) files[track] = toUtf8(file);
	}
	if (!files.empty()) json["music"] = std::move(files);
	if (!m_bpms.empty()) {
		json["bpm"] = 15 / m_bpms.front().step;
		json["bpmBegin"] = m_bpms.front().begin;
	}
	auto vocals = nlohmann::json::array();
	for (auto const& [id, track]: vocalTracks) vocals.push_back({{"id", id}, {"name", track.name}});
	if (!vocals.empty()) json["vocalTracks"] = std::move(vocals);
	auto instruments = nlohmann::json::array();
	for (auto const& [id, track]: instrumentTracks) instruments.push_back(id);
	if (!instruments.empty()) json["instrumentTracks"] = std::move(instruments);
	auto dances = nlohmann::json::array();
	for (auto const& [id, track]: danceTracks) dances.push_back(id);
	if (!dances.empty()) json["danceTracks"] = std::move(dances);
	// Never FULL: the notes are not cached, and a song read back from the cache must load them (see Song(json))
	json["loadStatus"] = std::min(loadStatus, LoadStatus::HEADER);
	return json;
}

bool Song::cacheIsCurrent() const {
	if (mtime == 0 || mtime != lastWriteTime(filename)) return false;  // 0: no time recorded (or no file); always re-parse
	if (folderMtime != lastWriteTime(path)) return false;  // e.g. the audio, cover or video was added, removed or renamed
	return filesMtime == filesTime();  // e.g. an INI song's MIDI file, or audio outside the folder
}

std::int64_t Song::filesTime() const {
	std::vector<fs::path const*> files{&cover, &background, &video, &midifilename};
	for (auto const& [track, file]: music) files.push_back(&file);  // std::map: always in the same order
	// FNV-1a over each file's name and time (a missing file has time 0)
	std::uint64_t hash = 14695981039346656037ull;
	bool any = false;
	auto mix = [&hash](void const* data, std::size_t size) {
		for (std::size_t i = 0; i < size; ++i) hash = (hash ^ static_cast<unsigned char const*>(data)[i]) * 1099511628211ull;
	};
	for (fs::path const* file: files) {
		if (file->empty()) continue;
		any = true;
		std::string const name = toUtf8(*file);
		std::int64_t const time = lastWriteTime(*file);
		mix(name.data(), name.size());
		mix(&time, sizeof time);
	}
	return any ? static_cast<std::int64_t>(hash) : 0;
}

// These three call sites all follow the same pattern: build a fresh SongParserFactory, ask it for a
// parser (it reads/sniffs song.filename and picks TxtSongParser/IniSongParser/XmlSongParser/SmSongParser),
// then call parse() once. A new parser instance is created every time rather than kept around, so no
// per-format state (e.g. a TXT song's GAP) can leak between calls or between unrelated songs.
Song::Song(fs::path const& path, fs::path const& filename):
  dummyVocal(TrackName::VOCAL_LEAD), path(path), filename(filename), randomIdx(rand())
{
	// Taken before parsing, so that a file changed during the parse is parsed again next time
	mtime = lastWriteTime(filename);
	folderMtime = lastWriteTime(path);
	SongParserFactory().create(*this)->parse(*this);
	filesMtime = filesTime();  // The files are only known once parsed
	collateUpdate();
}

Song::Song()
: dummyVocal(TrackName::VOCAL_LEAD), randomIdx(random<decltype(randomIdx)>(0)) {
}

void Song::reload(bool errorIgnore) {
	try {
		*this = Song(path, filename);
		SongParserFactory().create(*this)->parse(*this);
		collateUpdate();
	} catch (...) {
		if (!errorIgnore)
			throw;
	}
}

// Parses the notes on top of an already-loaded header (loadStatus == HEADER); a no-op if they're
// already loaded. Called when entering the sing screen, since notes aren't needed just to browse songs.
void Song::loadNotes(bool errorIgnore) {
	if (loadStatus == LoadStatus::FULL)
		return;
	try {
		SongParserFactory().create(*this)->parse(*this);
	} catch (...) {
		if (!errorIgnore) throw;
	}
}

void Song::dropNotes() {
	for (auto& trk : vocalTracks) {
		trk.second.notes.clear();
		trk.second.lineBegins.clear();
	}
	for (auto& trk : instrumentTracks) trk.second.nm.clear();
	for (auto& trk : danceTracks) trk.second.clear();
	b0rked.clear();
	loadStatus = LoadStatus::HEADER;
}

void Song::collateUpdate() {
	songMetadata collateInfo{ {"artist", artist}, {"title", title} };
	UnicodeUtil::collate(collateInfo);

	collateByTitle = collateInfo["title"] + "__" + collateInfo["artist"] + "__" + filename.string();
	collateByTitleOnly = collateInfo["title"];

	collateByArtist = collateInfo["artist"] + "__" + collateInfo["title"] + "__" + filename.string();
	collateByArtistOnly = collateInfo["artist"];
}

bool Song::getNextSection(double pos, SongSection& section) {
	for (auto& sect : songsections) {
		if (sect.begin > pos) {
			section = sect;
			return true;
		}
	}
	// returning false here will jump forward 5s (see screen_sing.cc)
	return false;
}

bool Song::getPrevSection(double pos, SongSection& section) {
	for (auto it = songsections.rbegin(); it != songsections.rend(); ++it) {
		// subtract 1 second so we can jump across a section
		if (it->begin < pos - 1.0) {
			section = *it;
			return true;
		}
	}
	// returning false here will jump backwards by 5s (see screen_sing.cc)
	return false;
}

bool Song::isBroken() const {
	return m_broken;
}

void Song::setBroken(bool broken) {
	m_broken = broken;
}

void Song::insertVocalTrack(std::string vocalTrack, VocalTrack track) {
	eraseVocalTrack(vocalTrack);
	vocalTracks.insert(std::make_pair(vocalTrack, track));
}

void Song::eraseVocalTrack(std::string vocalTrack) {
	vocalTracks.erase(vocalTrack);
}

VocalTrack& Song::getVocalTrack(std::string vocalTrack) {
	VocalTracks::iterator it = vocalTracks.find(vocalTrack);
	if (it != vocalTracks.end()) {
		return it->second;
	}
	else {
		it = vocalTracks.find(TrackName::VOCAL_LEAD);
		if (it != vocalTracks.end()) return it->second;
		else if (!vocalTracks.empty()) return vocalTracks.begin()->second;
		else return dummyVocal;
	}
}

VocalTrack& Song::getVocalTrack(unsigned idx) {
	if (idx >= static_cast<unsigned>(vocalTracks.size())) {
		return dummyVocal;
	}
	else {
		VocalTracks::iterator it = vocalTracks.begin();
		std::advance(it, idx);
		return it->second;
	}
}

std::string Song::str() const { return title + "  by  " + artist; }

std::string Song::strFull() const {
	return fmt::format(
		"{}\n"
		"{}\n"
		"{}\n"
		"{}\n"
		"{}",
		title, artist, genre, edition, path
	);
}

std::vector<std::string> Song::getVocalTrackNames() const {
	std::vector<std::string> result;
	for (auto const& kv : vocalTracks) result.push_back(kv.first);
	return result;
}

void Song::setTitle(std::string const& title) {
    this->title = title;

    collateUpdate();
}

void Song::setArtist(std::string const& artist) {
    this->artist = artist;

    collateUpdate();
}

Song::Year Song::getYear() const {
    return m_year;
}

void Song::setYear(Year year) {
    m_year = year;
}