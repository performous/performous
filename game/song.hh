#pragma once

#include "fs.hh"
#include "i18n.hh"
#include "log.hh"
#include "notes.hh"
#include "util.hh"

#include <nlohmann/json_fwd.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace TrackName {
	const std::string BGMUSIC = "background";
	const std::string INSTRUMENTAL = "Instrumental";
	const std::string PREVIEW = "Preview";
	const std::string GUITAR = "Guitar";
	const std::string GUITAR_COOP = "Coop guitar";
	const std::string GUITAR_RHYTHM = "Rhythm guitar";
	const std::string BASS = "Bass";
	const std::string KEYBOARD = "Keyboard";
	const std::string DRUMS = "Drums";
	const std::string DRUMS_SNARE = "Drums snare";
	const std::string DRUMS_CYMBALS = "Drums cymbals";
	const std::string DRUMS_TOMS = "Drums toms";
	const std::string VOCAL_LEAD = "Vocals";
	const std::string VOCAL_BACKING = "Vocals backing";
	#if 0 // Here is some dummy gettext calls to populate the dictionary
	_("Guitar") _("Coop guitar") _("Rhythm guitar") _("Bass") _("Drums") _("Vocals")  _("Harmonic 1") _("Harmonic 2") _("Harmonic 3")
	#endif
}

class ScreenSing;

/**
* Represents one song: its metadata (title, artist, BPM, file paths, ...) and, once loaded, its notes.
*
* Loading happens in two phases, tracked by loadStatus:
*   - HEADER: metadata only. Cheap enough to do for every song in the library on startup (see Songs),
*     which is why the constructors and reload() only ever load up to this point.
*   - FULL: metadata + notes, loaded on demand via loadNotes() right before a song is actually sung,
*     since notes can be large and aren't needed just to list a song in the browser.
* PARSERERROR marks a song whose header failed some late validation (e.g. its audio file is missing)
* but that should still show up in the browser (as broken) rather than be silently dropped.
*
* Song itself knows nothing about any particular file format. Parsing is delegated: SongParserFactory
* (songparserfactory.hh) sniffs the file content and builds the matching ISongParser (isongparser.hh)
* implementation -- TxtSongParser, IniSongParser, XmlSongParser or SmSongParser
* (songparser-{txt,ini,xml,sm}.*). INI songs have no notes of their own; they pull them from a companion
* MIDI file via the free functions in midiparser.*. Logic shared across formats (BPM/timing math, the
* header-then-notes control flow, file auto-detection) lives as free functions under SongParserUtil
* (songparserutil.*) rather than in a shared base class, so each format parser only carries the state it
* actually needs.
*
* To add a new format: implement ISongParser in a new songparser-<format>.hh/.cc pair, then wire its
* detection into SongParserFactory::create.
*
* Playback/UI-facing methods that pull in ffmpeg or ScreenSing (status(), getDurationSeconds(),
* getPreviewStart()) live in song_playback.cc rather than here, so song.cc itself stays light enough to
* link into the parser unit tests without dragging in the audio/graphics stack.
**/
class Song {
public:
	/// Is the song parsed from the file yet?
	enum class LoadStatus { NONE = 0, HEADER = 1, FULL = 2, PARSERERROR = -1 } loadStatus = LoadStatus::NONE;
	/// status of song
	enum class Status { NORMAL, INSTRUMENTAL_BREAK, FINISHED };
	enum class Type { NONE, TXT, XML, INI, SM } type = Type::NONE;  ///< Set by SongParserFactory once the file format is known.
	VocalTracks vocalTracks; ///< notes for the sing part
	VocalTrack dummyVocal; ///< notes for the sing part
	InstrumentTracks instrumentTracks; ///< guitar etc. notes for this song
	DanceTracks danceTracks; ///< dance tracks
	fs::path path; ///< path of songfile
	fs::path filename; ///< name of songfile
	fs::path midifilename; ///< name of midi file in FoF format
	struct BPM {
		BPM (double _begin, double _ts, float bpm) :
		begin (_begin), step (0.25 * 60.0 / bpm), ts (_ts) {}
		double begin;  // Time in seconds
		double step;  // Seconds per quarter note
		double ts;
	};
	std::vector<BPM> m_bpms;
	std::vector<std::string> category; ///< category of song
	std::string genre; ///< genre
	std::string tags; ///< tags
	std::string edition; ///< license
	std::string title; ///< songtitle
	std::string artist; ///< artist
	std::string text; ///< songtext
	std::string creator; ///< creator
	std::string language; ///< language
	std::string providedBy; ///< source of the mapped file.
	std::string comment; ///< comment of the mapped file.
	std::string version; ///< version of the mapped file.
	using MusicFiles = std::map<std::string, fs::path>;
	MusicFiles music; ///< music files (background, guitar, rhythm/bass, drums, vocals)
	fs::path cover; ///< cd cover
	fs::path background; ///< background image
	fs::path video; ///< video
	std::string collateByTitle;  ///< String for sorting by title, artist
	std::string collateByTitleOnly;  ///< String for sorting by title only
	std::string collateByArtist;  ///< String for sorting by artist, title
	std::string collateByArtistOnly;  ///< String for sorting by artist only
	double videoGap = 0.0; ///< gap between audio and video start
	double start = 0.0; ///< start of song
	double end = 0.0; ///< end of song
	int year = 0; ///< year song was released
	double preview_start = getNaN(); ///< starting time for the preview
	double m_duration = 0.0;
	using Stops = std::vector<std::pair<double,double> >;
	Stops stops; ///< related to dance
	using Beats = std::vector<double>;
	Beats beats; ///< related to instrument and dance
	bool hasBRE = false; ///< is there a Big Rock Ending? (used for drums only)
	std::string b0rked; ///< Is something broken? (so that user can be notified)
	struct SongSection {
		std::string name;
		double begin;
		SongSection(std::string const& name, const double begin): name(name), begin(begin) {}
	};
	std::vector<SongSection> songsections; ///< vector of song sections
	int randomIdx{ random<decltype(randomIdx)>(0) }; ///< sorting index used for random order
	// Modification times when the header was parsed, for song cache invalidation (see cacheIsCurrent).
	std::int64_t mtime = 0; ///< of the song file
	std::int64_t folderMtime = 0; ///< of the song folder: changes when files are added, removed or renamed in it
	std::int64_t filesMtime = 0; ///< of the files the song refers to (audio, images, video, MIDI), combined; see filesTime()

	// Functions only below this line
	explicit Song(nlohmann::json const& song);  ///< Load header fields from a cached JSON entry (fast path; loadStatus ends up at most HEADER).
	nlohmann::json toCacheJson() const;  ///< The song cache entry for this song's header; Song(json) reads it back.
	bool cacheIsCurrent() const;  ///< True if the files on disk are unchanged since the header was parsed.
	/// One value for the modification times of the files the song refers to, which may be outside its folder (e.g.
	/// "#MP3:../album.mp3"); changes when any of them is added, removed or modified, and is 0 if there are none.
	std::int64_t filesTime() const;
	Song(fs::path const& path, fs::path const& filename);  ///< Parse a song file's header from disk via SongParserFactory.
	Song();  ///< Empty, unparsed song; callers populate fields directly (used by tests).
	Song(Song const&) noexcept = default;
	Song(Song&&) noexcept = default;
	Song& operator=(Song const&) = default;

	void reload(bool errorIgnore = true);  ///< Re-run the parser from scratch (e.g. after the file on disk has changed).
	void loadNotes(bool errorIgnore = true);  ///< Load note data (called when entering singing screen, headers preloaded).
	void dropNotes();  ///< Remove note data (when exiting singing screen), to conserve RAM
	void insertVocalTrack(std::string vocalTrack, VocalTrack track);
	void eraseVocalTrack(std::string vocalTrack = TrackName::VOCAL_LEAD);
	std::string str() const;  ///< Return "title by artist" string for UI
	std::string strFull() const;  ///< Return multi-line full song info (used for searching)
	/** Get the song status at a given timestamp **/
	Status status(double time, ScreenSing* song);
	// Get a selected track, or VOCAL_LEAD if not found or the first one if not found
	VocalTrack& getVocalTrack(std::string vocalTrack = TrackName::VOCAL_LEAD);
	VocalTrack& getVocalTrack(unsigned idx = 0);
	std::vector<std::string> getVocalTrackNames() const;
	double getDurationSeconds();
	bool hasDance() const { return !danceTracks.empty(); }
	bool hasDrums() const { return instrumentTracks.find(TrackName::DRUMS) != instrumentTracks.end(); }
	bool hasKeyboard() const { return instrumentTracks.find(TrackName::KEYBOARD) != instrumentTracks.end(); }
	bool hasGuitars() const { return instrumentTracks.size() - hasDrums() - hasKeyboard(); }
	bool hasVocals() const { return !vocalTracks.empty(); }
	bool hasDuet() const { return vocalTracks.size() > 1; }
	bool hasSoloVocals() const { return vocalTracks.size() == 1; }
	bool hasDuetVocals() const { return vocalTracks.size() == 2; }
	bool hasControllers() const { return !danceTracks.empty() || !instrumentTracks.empty(); }
	bool getNextSection(double pos, SongSection &section);
	bool getPrevSection(double pos, SongSection &section);
	double getPreviewStart();

	bool isBroken() const;
	void setBroken(bool broken = true);

	void setTitle(std::string const&);
	void setArtist(std::string const&);

	using Year = unsigned;

	Year getYear() const;
	void setYear(Year year);

private:
	void collateUpdate();   ///< Rebuild collate variables (used for sorting) from other strings

	bool m_broken = false;
	Year m_year = 0; 
};

/// Thrown by song parsers when there is an error
struct SongParserException: public std::runtime_error {
	/// constructor
	SongParserException(Song& s, std::string const& msg, unsigned int linenum = 1, bool showInGUI = true): runtime_error(msg), m_filename(s.filename), m_linenum(linenum) {
		if (showInGUI) {
			fmt::format_to(std::back_inserter(s.b0rked), fmt::runtime("{}{}"), !s.b0rked.empty() ? "\n" : "", msg);
		}
	}
	~SongParserException() noexcept = default;
	fs::path const& file() const { return m_filename; } ///< file in which the error occured
	unsigned int line() const { return m_linenum; } ///< line in which the error occured
private:
	fs::path m_filename;
	unsigned int m_linenum;
};

using SongPtr = std::shared_ptr<Song>;
using SongCollection = std::vector<SongPtr>;

template <>
struct fmt::formatter<SongParserException>: formatter<std::string_view> {
	// Format function
	template <typename FormatContext>
	auto format(const SongParserException& e, FormatContext& ctx) const{
		std::string ret{fmt::format("Error parsing songfile={}", e.file())};
		if (e.line()) fmt::format_to(std::back_inserter(ret), ", line={}", e.line());
		fmt::format_to(std::back_inserter(ret), ":\n{}{}", SpdLogger::newLineDec, e.what());

		// Write the scancode name to the output
		return formatter<std::string_view>::format(ret, ctx);
	}
};
