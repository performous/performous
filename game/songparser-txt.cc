#include "songparser-txt.hh"

#include "fs.hh"
#include "log.hh"
#include "songparserutil.hh"
#include "unicode.hh"
#include "util.hh"

#include <fmt/format.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <vector>

/// @file
/// Functions used for parsing the UltraStar TXT song format

using namespace SongParserUtil;

TxtSongParser::TxtSongParser(std::string content) : m_ss(std::move(content)) {}

bool TxtSongParser::getline(std::string& line) { return SongParserUtil::getLine(m_ss, line, m_linenum); }

void TxtSongParser::parse(Song& song) {
	try {
		SongParserUtil::parseSong(song,
			[this](Song& s) { txtParseHeader(s); },
			[this](Song& s) { txtParse(s); SongParserUtil::finalize(s, 0, 0, m_gap); });
		// The header names no audio (so the song stays broken), but parseSong found some in the song folder
		if (song.loadStatus == Song::LoadStatus::PARSERERROR && fs::exists(song.music[TrackName::BGMUSIC])) {
			SpdLogger::info(LogSystem::SONGPARSER, "TXT Parser ({}) -- Song file missing from the header, but local file={} is present in the song folder.", song.filename, song.music[TrackName::BGMUSIC].filename());
		}
	}
	catch (SongParserException&) {
		throw;
	}
	catch (std::exception& e) {
		throw SongParserException(song, fmt::format("Caught exception={}", e.what()), m_linenum, false);
	}
}

/// 'Magick' to check if this file looks like correct format
bool TxtSongParser::check(std::string const& data) {
	return data[0] == '#' && data[1] >= 'A' && data[1] <= 'Z';
}

/// Parse header data for Songs screen
void TxtSongParser::txtParseHeader(Song& song) {
	std::string line;
	song.insertVocalTrack(TrackName::VOCAL_LEAD, VocalTrack(TrackName::VOCAL_LEAD)); // Dummy note to indicate there is a track
	while (getline(line) && txtParseField(song, line)) {}
	if (song.title.empty() || song.artist.empty()) throw SongParserException(song, "Required header fields missing", 0);
	if (!fs::exists(song.music[TrackName::BGMUSIC]))
	{
		song.loadStatus = Song::LoadStatus::PARSERERROR;
		SpdLogger::error(LogSystem::SONGPARSER, "TXT Parser ({}) -- Required song file is not available at path={}", song.filename, song.music[TrackName::BGMUSIC].string());
	}
	if (m_bpm != 0.0f)
		addBPM(song, 0, m_bpm, m_gap);
}

namespace {
	/// The sung notes of a lyrics line, and the period they span
	struct Line {
		Notes notes;
		double begin() const { return notes.front().begin; }
		double end() const { return std::max_element(notes.begin(), notes.end(), Note::ltEnd)->end; }
	};

	std::vector<Line> splitLines(Notes const& notes) {
		std::vector<Line> lines;
		bool lineStart = true;
		for (auto const& n: notes) {
			if (n.type == Note::Type::SLEEP) { lineStart = true; continue; }
			if (lineStart) lines.emplace_back();
			lines.back().notes.push_back(n);
			lineStart = false;
		}
		return lines;
	}

	/// Merge the parts of a duet into one that a single player can sing. The lead's part is kept as it is. What the
	/// second singer sings at the same time is shortened if it only overlaps the edge of a line, and discarded otherwise.
	/// A line that would lose more than half of its notes is discarded whole, as the words left would make no sense.
	Notes mergeDuet(Song const& song, Notes const& leadNotes, Notes const& secondNotes) {
		struct PlacedNote { Note note; std::size_t line; };
		std::vector<PlacedNote> placed;
		auto const leadLines = splitLines(leadNotes);
		for (std::size_t i = 0; i < leadLines.size(); ++i) {
			for (auto const& n: leadLines[i].notes) placed.push_back({n, i});
		}
		auto overlapsLead = [&](Note const& n) {
			return std::any_of(leadNotes.begin(), leadNotes.end(), [&](Note const& l) {
				return l.type != Note::Type::SLEEP && l.begin < n.end && n.begin < l.end;
			});
		};
		// Whether a note in a pause of a line has the same syllable as the note before or after the pause
		auto repeatsLead = [](Line const& line, Note const& n) {
			auto same = [&](Note const& l) { return UnicodeUtil::toUpper(trim(l.syllable)) == UnicodeUtil::toUpper(trim(n.syllable)); };
			auto const next = std::find_if(line.notes.begin(), line.notes.end(), [&](Note const& l) { return l.begin >= n.end; });
			return (next != line.notes.end() && same(*next)) || (next != line.notes.begin() && same(*std::prev(next)));
		};
		std::size_t shortened = 0, discarded = 0;
		std::size_t lineId = leadLines.size();
		for (auto const& line: splitLines(secondNotes)) {
			std::vector<PlacedNote> kept;
			std::size_t own = 0, cut = 0;
			bool const free = std::none_of(line.notes.begin(), line.notes.end(), overlapsLead);
			for (Note n: line.notes) {
				// Sung by both: the lead's part has it already
				if (std::any_of(leadNotes.begin(), leadNotes.end(), [&](Note const& l) { return Note::equal(l, n); })) continue;
				++own;
				auto const at = std::find_if(leadLines.begin(), leadLines.end(), [&](Line const& l) { return l.begin() < n.end && n.begin < l.end(); });
				if (at == leadLines.end()) { kept.push_back({n, lineId}); continue; }
				if (!overlapsLead(n)) {  // Sung in a pause of the lead's line, so it becomes part of that line
					if (!free && repeatsLead(*at, n)) continue;  // Not an echo, but the same words sung slightly out of step
					kept.push_back({n, static_cast<std::size_t>(at - leadLines.begin())});
					continue;
				}
				double const half = 0.5 * (n.end - n.begin);
				if (at->begin() - n.begin >= half) n.end = at->begin();
				else if (n.end - at->end() >= half) n.begin = at->end();
				if (overlapsLead(n)) continue;
				kept.push_back({n, lineId});
				++cut;
			}
			if (2 * kept.size() < own) { kept.clear(); cut = 0; }
			placed.insert(placed.end(), kept.begin(), kept.end());
			shortened += cut;
			discarded += own - kept.size();
			++lineId;
		}
		std::stable_sort(placed.begin(), placed.end(), [](PlacedNote const& a, PlacedNote const& b) { return a.note.begin < b.note.begin; });

		Notes merged;
		for (std::size_t i = 0; i < placed.size(); ++i) {
			if (i > 0 && placed[i].line != placed[i - 1].line) {
				Note lineBreak;
				lineBreak.type = Note::Type::SLEEP;
				lineBreak.begin = lineBreak.end = merged.back().end;
				merged.push_back(lineBreak);
			}
			merged.push_back(placed[i].note);
		}
		if (shortened + discarded > 0) {
			SpdLogger::info(LogSystem::SONGPARSER, "TXT Parser ({}) -- Merged both singers into one track, notes of the second singer that overlap the first: shortened={}, discarded={}.", song.filename, shortened, discarded);
		}
		return merged;
	}
}

/// Parse notes
void TxtSongParser::txtParse(Song& song) {
	std::string line;
	m_curSinger = CurrentSinger::P1;
	if (!song.vocalTracks.empty()) { song.vocalTracks.clear(); }
	song.insertVocalTrack(TrackName::VOCAL_LEAD, VocalTrack(TrackName::VOCAL_LEAD));
	song.insertVocalTrack(DUET_P2, VocalTrack(DUET_P2));
	while (getline(line) && txtParseField(song, line)) {} // Parse the header again
	txtResetState(song);
	while (txtParseNote(song, line) && getline(line)) {} // Parse notes
	// Workaround for the terminating : 1 0 0 line, written by some converters
	// FIXME: Should we do this for all tracks?

	for (auto const& name: { TrackName::VOCAL_LEAD, DUET_P2 }) {
		Notes& notes = song.getVocalTrack(name).notes;
		auto it = notes.rbegin();
		if (!notes.empty() && it->type != Note::Type::SLEEP && it->begin == it->end) notes.pop_back();
		if (notes.empty()) song.eraseVocalTrack(name);
	}

	if (song.hasDuet()) {
		VocalTrack const& lead = song.getVocalTrack(TrackName::VOCAL_LEAD);
		VocalTrack const& second = song.getVocalTrack(DUET_P2);
		VocalTrack merged(lead.name + " & " + second.name);
		merged.notes = mergeDuet(song, lead.notes, second.notes);
		for (auto const& n: merged.notes) {
			if (n.type == Note::Type::SLEEP) continue;
			merged.noteMin = std::min(merged.noteMin, n.note);
			merged.noteMax = std::max(merged.noteMax, n.note);
		}
		song.insertVocalTrack(DUET_BOTH, merged);
	}
}

bool TxtSongParser::txtParseField(Song& song, std::string const& line) {
	if (line.empty()) return true;
	if (line[0] != '#') return false;
	std::string::size_type pos = line.find(':');
	if (pos == std::string::npos) throw SongParserException(song, "Invalid txt format, should be #key:value", m_linenum);
	std::string key = UnicodeUtil::toUpper(trim(line.substr(1, pos - 1)));
	std::string value = trim(line.substr(pos + 1));
	if (value.empty()) return true;

	// Parse header data that is stored in the parser rather than in song (and thus needs to be read every time)
	if (key == "BPM") assign(m_bpm, value);
	else if (key == "RELATIVE") assign(m_relative, value);
	else if (key == "GAP") { assign(m_gap, value); m_gap *= 1e-3; }
	else if (key == "DUETSINGERP1" || key == "P1") song.insertVocalTrack(TrackName::VOCAL_LEAD, VocalTrack(value.substr(value.find_first_not_of(" "))));
	// Strong hint that this is a duet, so it will be readily displayed with two singers in browser and properly filtered
	else if (key == "DUETSINGERP2" || key == "P2") song.insertVocalTrack(DUET_P2, VocalTrack(value.substr(value.find_first_not_of(" "))));

	if (song.loadStatus >= Song::LoadStatus::HEADER) return true;  // Only re-parsing now, skip any other data

	// Parse header data that is directly stored in song
	if (key == "TITLE") song.title = value.substr(value.find_first_not_of(" :"));
	else if (key == "ARTIST") song.artist = value.substr(value.find_first_not_of(" "));
	else if (key == "EDITION") song.edition = value.substr(value.find_first_not_of(" "));
	else if (key == "GENRE") song.genre = value.substr(value.find_first_not_of(" "));
	else if (key == "CREATOR") song.creator = value.substr(value.find_first_not_of(" "));
	else if (key == "COVER") song.cover = absolute(value, song.path);
	else if (key == "MP3" || key == "AUDIO") song.music[TrackName::BGMUSIC] = absolute(value, song.path);
	else if (key == "INSTRUMENTAL") song.music[TrackName::INSTRUMENTAL] = absolute(value, song.path);
	else if (key == "VOCALS") song.music[TrackName::VOCAL_LEAD] = absolute(value, song.path);
	else if (key == "VIDEO") song.video = absolute(value, song.path);
	else if (key == "BACKGROUND") song.background = absolute(value, song.path);
	else if (key == "START") assign(song.start, value);
	else if (key == "END") assign(song.end, value);
	else if (key == "YEAR") assign(song.year, value);
	else if (key == "VIDEOGAP") assign(song.videoGap, value);
	else if (key == "PREVIEWSTART") assign(song.preview_start, value);
	else if (key == "LANGUAGE") song.language = value.substr(value.find_first_not_of(" "));
	else if (key == "PROVIDEDBY") song.providedBy = value.substr(value.find_first_not_of(" "));
	else if (key == "COMMENT") song.comment = value.substr(value.find_first_not_of(" "));
	else if (key == "TAGS") song.tags = value.substr(value.find_first_not_of(" "));
	return true;
}

namespace {
	const int MAX_STARTBEAT = 262144; // 2^18, about 2 hours on an average song (depends on BPM)
	const int MAX_LENGTH = 2048; // A very long note
}

/// Parse one line of the notes section; false once the notes end
bool TxtSongParser::txtParseNote(Song& song, std::string line) {
	if (line.empty() || line == "\r") return true;
	if (line[0] == '#') throw SongParserException(song, "Key found in the middle of notes", m_linenum);
	if (line[line.size() - 1] == '\r') line.erase(line.size() - 1);
	if (line[0] == 'E') return false;
	if (line[0] == 'B') txtParseBPM(song, line);
	else if (line[0] == 'P') txtParsePlayer(song, line);
	else {
		unsigned ts = 0;
		Note n = txtReadNote(song, line, ts);
		txtAddNote(song, n, ts);
	}
	return true;
}

/// B line: a change of tempo from the beat given
void TxtSongParser::txtParseBPM(Song& song, std::string const& line) {
	std::istringstream iss(line);
	int ts;
	float bpm;
	iss.ignore();
	if (!(iss >> ts >> bpm) || ts < 0 || ts > MAX_STARTBEAT)
		throw SongParserException(song, "Invalid BPM line format", m_linenum);
	addBPM(song, static_cast<unsigned int>(ts), bpm, m_gap);
}

/// P line: who sings the notes that follow (P1, P2 or P3 for both, with or without a space)
void TxtSongParser::txtParsePlayer(Song& song, std::string const& line) {
	if (m_relative) // FIXME?
		throw SongParserException(song, "Relative note timing not supported with multiple singers", m_linenum);
	if (line.size() < 2) throw SongParserException(song, fmt::format("Invalid player info line [too short]: {}", line), m_linenum);
	else if (line[1] == '1') m_curSinger = CurrentSinger::P1;
	else if (line[1] == '2') m_curSinger = CurrentSinger::P2;
	else if (line[1] == '3') m_curSinger = CurrentSinger::BOTH;
	else if (line.size() < 3) throw SongParserException(song, fmt::format("Invalid player info line [too short]: {}", line), m_linenum);
	else if (line[2] == '1') m_curSinger = CurrentSinger::P1;
	else if (line[2] == '2') m_curSinger = CurrentSinger::P2;
	else if (line[2] == '3') m_curSinger = CurrentSinger::BOTH;
	else throw SongParserException(song, fmt::format("Invalid player info line [malformed]: {}", line), m_linenum);
	txtResetState(song);
}

/// Read a note or sleep line into a note; ts gets the beat where it begins
Note TxtSongParser::txtReadNote(Song& song, std::string const& line, unsigned& ts) {
	std::istringstream iss(line);
	Note n;
	n.type = Note::Type(iss.get());
	ts = m_txt.prevts;
	switch (n.type) {
		case Note::Type::NORMAL:
		case Note::Type::RAP:
		case Note::Type::FREESTYLE:
		case Note::Type::GOLDEN:
		case Note::Type::GOLDENRAP:
			txtReadSungNote(song, iss, n, ts);
			break;
		case Note::Type::SLEEP:
			txtReadSleep(song, iss, n, ts);
			break;
		case Note::Type::SLIDE:
		case Note::Type::TAP:
		case Note::Type::HOLDBEGIN:
		case Note::Type::HOLDEND:
		case Note::Type::ROLL:
		case Note::Type::MINE:
		case Note::Type::LIFT:
		default:
			throw SongParserException(song, "Unknown note type", m_linenum);
	}
	n.begin = tsTime(song, ts, m_gap);
	return n;
}

/// The rest of a sung note line: beat, length, pitch, then the syllable
void TxtSongParser::txtReadSungNote(Song& song, std::istringstream& iss, Note& n, unsigned& ts) {
	int readTs = 0;  // read as signed int to check for negative values
	int readLength = 0;
	unsigned int length = 0;
	if (!(iss >> readTs >> readLength >> n.note) || readTs < 0 || readTs > MAX_STARTBEAT || readLength < 0 || readLength > MAX_LENGTH)
		throw SongParserException(song, "Invalid note line format", m_linenum);
	ts = static_cast<unsigned int>(readTs);
	length = static_cast<unsigned int>(readLength);
	if (length < 1) {
		SpdLogger::info(LogSystem::SONGPARSER, "TXT Parser ({}, line {}) -- Notes must have positive durations.", song.filename, m_linenum);
		length = 1;
	}
	n.notePrev = n.note; // No slide notes in TXT yet.
	if (m_relative) ts += m_txt.relativeShift;
	if (iss.get() == ' ') std::getline(iss, n.syllable);
	n.end = tsTime(song, ts + length, m_gap);
}

/// The rest of a sleep line (line break): its beat, and in relative timing the beat where the next line counts from
void TxtSongParser::txtReadSleep(Song& song, std::istringstream& iss, Note& n, unsigned& ts) {
	unsigned int end;
	if (!(iss >> ts >> end)) end = ts;
	if (m_relative) {
		ts += m_txt.relativeShift;
		end += m_txt.relativeShift;
		m_txt.relativeShift = end;
	}
	n.end = tsTime(song, end, m_gap);
}

/// Add a note read from the file to the track of the current singer, unless it must be left out
void TxtSongParser::txtAddNote(Song& song, Note& n, unsigned ts) {
	VocalTrack& vocal = song.getVocalTrack(
	  (m_curSinger == CurrentSinger::P1) || (m_curSinger == CurrentSinger::BOTH)
	  ? TrackName::VOCAL_LEAD : DUET_P2);
	Notes& notes = vocal.notes;
	if (m_relative && notes.empty()) m_txt.relativeShift = ts;
	m_txt.prevts = ts;
	// FIXME: These work-arounds don't work for P3 (both singers) case
	if (n.begin < m_txt.prevtime && txtSkipOverlapping(song, notes, n)) return;
	double prevtime = m_txt.prevtime;
	m_txt.prevtime = n.end;
	if (n.type != Note::Type::SLEEP && n.end > n.begin) {
		vocal.noteMin = std::min(vocal.noteMin, n.note);
		vocal.noteMax = std::max(vocal.noteMax, n.note);
	}
	if (n.type == Note::Type::SLEEP) {
		if (notes.empty()) return; // Ignore sleeps at song beginning
		else {
			Note& p = notes.back();
			n.begin = n.end = prevtime; // Normalize sleep notes

			if (p.type == Note::Type::SLEEP) return; // Ignore consecutive sleeps
		}
	}
	notes.push_back(n);
	if (m_curSinger == CurrentSinger::BOTH) { song.getVocalTrack(DUET_P2).notes.push_back(n); }
}

/// A note that begins before the previous one ends (b0rked file): whether to skip it, recorded in song.b0rked
bool TxtSongParser::txtSkipOverlapping(Song& song, Notes const& notes, Note const& n) {
	// Overlaps are skipped rather than reported as errors, because too many songs have them
	if (notes.empty()) throw SongParserException(song, "The first note has a negative timestamp");
	Note const& p = notes.back();
	if (p.begin <= n.begin) return false;
	std::string msg{fmt::format("Skipped overlapping notes: {} and {}.", p.syllable, n.syllable)};
	fmt::format_to(std::back_inserter(song.b0rked), fmt::runtime("{}{}"), !song.b0rked.empty() ? "\n" : "", msg);
	SpdLogger::notice(LogSystem::SONGPARSER, "TXT Parser ({}) -- {}.", song.filename, msg);
	return true;
}

void TxtSongParser::txtResetState(Song& song) {
	m_txt = TXTState();
	song.m_bpms.clear();
	if (m_bpm != 0.0f) { addBPM (song, 0, m_bpm, m_gap); }
}
