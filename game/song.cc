#include "song.hh"

#include "json.hh"
#include "log.hh"
#include "songparserfactory.hh"
#include "unicode.hh"
#include "util.hh"

#include <algorithm>
#include <limits>
#include <optional>

Song::Song(nlohmann::json const& song)
: dummyVocal(TrackName::VOCAL_LEAD), randomIdx(rand()) {
	path = getJsonEntry<std::string>(song, "txtFileFolder").value_or("");
	filename = getJsonEntry<std::string>(song, "txtFile").value_or("");
	mtime = getJsonEntry<std::int64_t>(song, "mtime").value_or(0);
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
	cover = getJsonEntry<std::string>(song, "cover").value_or("");
	background = getJsonEntry<std::string>(song, "background").value_or("");
	video = getJsonEntry<std::string>(song, "videoFile").value_or("");
	midifilename = getJsonEntry<std::string>(song, "midiFile").value_or("");
	videoGap = getJsonEntry<double>(song, "videoGap").value_or(0.0);
	start = getJsonEntry<double>(song, "start").value_or(0.0);
	end = getJsonEntry<double>(song, "end").value_or(0.0);
	year = getJsonEntry<int>(song, "year").value_or(0.0);
	preview_start = getJsonEntry<double>(song, "previewStart").value_or(0.0);
	m_duration = getJsonEntry<double>(song, "duration").value_or(0.0);
	music[TrackName::BGMUSIC] = getJsonEntry<std::string>(song, "songFile").value_or("");
	music[TrackName::INSTRUMENTAL] = getJsonEntry<std::string>(song, "instrumental").value_or("");
	music[TrackName::VOCAL_LEAD] = getJsonEntry<std::string>(song, "vocals").value_or("");
	music[TrackName::VOCAL_BACKING] = getJsonEntry<std::string>(song, "vocalsBacking").value_or("");
	music[TrackName::PREVIEW] = getJsonEntry<std::string>(song, "preview").value_or("");
	music[TrackName::GUITAR] = getJsonEntry<std::string>(song, "guitar").value_or("");
	music[TrackName::BASS] = getJsonEntry<std::string>(song, "bass").value_or("");
	music[TrackName::DRUMS] = getJsonEntry<std::string>(song, "drums").value_or("");
	music[TrackName::DRUMS_SNARE] = getJsonEntry<std::string>(song, "drumsSnare").value_or("");
	music[TrackName::DRUMS_CYMBALS] = getJsonEntry<std::string>(song, "drumsCymbals").value_or("");
	music[TrackName::DRUMS_TOMS] = getJsonEntry<std::string>(song, "drumsToms").value_or("");
	music[TrackName::KEYBOARD] = getJsonEntry<std::string>(song, "keyboard").value_or("");
	music[TrackName::GUITAR_COOP] = getJsonEntry<std::string>(song, "guitarCoop").value_or("");
	music[TrackName::GUITAR_RHYTHM] = getJsonEntry<std::string>(song, "guitarRhythm").value_or("");

	// Never load loadStatus as:
	// FULL - As that is only true after it has been fully parsed. A song loaded
	//        from cache only ever has the header information at best and should
	//        not be considered fully parsed
	// NONE - As it causes song endTime to be NaN
	auto const cached = getJsonEntry<LoadStatus>(song, "loadStatus").value_or(LoadStatus::HEADER);
	loadStatus = (cached == LoadStatus::PARSERERROR) ? LoadStatus::PARSERERROR : LoadStatus::HEADER;

	collateByTitle = getJsonEntry<std::string>(song, "collateByTitle").value_or("");
	collateByTitleOnly = getJsonEntry<std::string>(song, "collateByTitleOnly").value_or("");
	collateByArtist = getJsonEntry<std::string>(song, "collateByArtist").value_or("");
	collateByArtistOnly = getJsonEntry<std::string>(song, "collateByArtistOnly").value_or("");

	for (size_t i = 0; i < getJsonEntry<size_t>(song, "vocalTracks").value_or(0); i++) {
		std::string track = "DummyTrack" + std::to_string(i);
		insertVocalTrack(track, VocalTrack(track));
	}

	if (getJsonEntry<bool>(song, "keyboardTracks").value_or(false)) {
		instrumentTracks.insert(make_pair(TrackName::KEYBOARD, InstrumentTrack(TrackName::KEYBOARD)));
	}

	if (getJsonEntry<bool>(song, "drumTracks").value_or(false)) {
		instrumentTracks.insert(make_pair(TrackName::DRUMS, InstrumentTrack(TrackName::DRUMS)));
		instrumentTracks.insert(make_pair(TrackName::DRUMS_SNARE, InstrumentTrack(TrackName::DRUMS_SNARE)));
		instrumentTracks.insert(make_pair(TrackName::DRUMS_CYMBALS, InstrumentTrack(TrackName::DRUMS_CYMBALS)));
		instrumentTracks.insert(make_pair(TrackName::DRUMS_TOMS, InstrumentTrack(TrackName::DRUMS_TOMS)));
	}
	if (getJsonEntry<bool>(song, "danceTracks").value_or(false)) {
		DanceDifficultyMap danceDifficultyMap;
		danceTracks.insert(std::make_pair("dance-single", danceDifficultyMap));
	}
	if (getJsonEntry<bool>(song, "guitarTracks").value_or(false)) {
		instrumentTracks.insert(std::make_pair(TrackName::GUITAR, InstrumentTrack(TrackName::GUITAR)));
	}
	if (song.contains("bpm")) {
		m_bpms.push_back(BPM(0, 0, song.at("bpm").get<float>()));
	}
	collateUpdate();
}

// These three call sites all follow the same pattern: build a fresh SongParserFactory, ask it for a
// parser (it reads/sniffs song.filename and picks TxtSongParser/IniSongParser/XmlSongParser/SmSongParser),
// then call parse() once. A new parser instance is created every time rather than kept around, so no
// per-format state (e.g. a TXT song's GAP) can leak between calls or between unrelated songs.
Song::Song(fs::path const& path, fs::path const& filename):
  dummyVocal(TrackName::VOCAL_LEAD), path(path), filename(filename), randomIdx(rand())
{
	if (fs::is_regular_file(path)) {
		mtime = static_cast<int64_t>(fs::last_write_time(path).time_since_epoch().count());  // .count() can return __int128
	}
	SongParserFactory().create(*this)->parse(*this);
	collateUpdate();
}

Song::Song()
: dummyVocal(TrackName::VOCAL_LEAD), randomIdx(rand()) {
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
