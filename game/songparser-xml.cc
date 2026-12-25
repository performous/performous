#include "songparser-xml.hh"

#include "i18n.hh"
#include "songparserutil.hh"
#include "unicode.hh"
#include "util.hh"
#include "xml.hh"

#include <boost/algorithm/string.hpp>
#include <fmt/format.h>

#include <optional>
#include <regex>
#include <stdexcept>
#include <string_view>
#include <vector>

/// @file
/// Functions used for parsing the SingStar XML song format

using namespace SongParserUtil;

XmlSongParser::XmlSongParser(std::string content) : m_ss(std::move(content)) {}

void XmlSongParser::parse(Song& song) {
	try {
		SongParserUtil::parseSong(song,
			[this](Song& s) { xmlParseHeader(s); },
			[this](Song& s) { xmlParse(s); SongParserUtil::finalize(s, 0, 0, 0.0); });
	}
	catch (SongParserException&) {
		throw;
	}
	catch (std::exception& e) {
		throw SongParserException(song, fmt::format("Caught exception={}", e.what()), 0, false);
	}
}

/// 'Magick' to check if this file looks like correct format
bool XmlSongParser::check(std::string const& data) {
	return data.size() >= 2 && data.compare(0, 2, "<?") == 0;
}

namespace {
	/// Value of a mandatory attribute; throws (instead of dereferencing null) when a song file omits it
	std::string requiredAttribute(tinyxml2::XMLElement const& elem, std::string const& name) {
		if (auto attr = xml::findAttribute(elem, name)) return *attr;
		throw std::runtime_error("Missing XML attribute " + name + " in element " + xml::name(elem));
	}

	/// Extract the stated encoding attribute from an XML declaration (e.g. <?xml version="1.0" encoding="ISO-8859-1"?>), if present.
	std::optional<std::string> declaredXmlEncoding(std::string_view sv) {
		if (sv.substr(0, 5) != "<?xml") return std::nullopt;
		auto const end = sv.find("?>");
		if (end == std::string_view::npos) return std::nullopt;
		std::string const decl(sv.substr(0, end));
		static std::regex const encodingRegex(R"re(encoding\s*=\s*(?:"([^"]+)"|'([^']+)'))re");
		std::smatch match;
		if (std::regex_search(decl, match, encodingRegex)) {
			return match[1].matched ? match[1].str() : match[2].str();
		}
		return std::nullopt;
	}

	struct SSDom {
		tinyxml2::XMLDocument doc;
		std::optional<xml::ElementRef> melody;

		SSDom(std::stringstream const& _ss) {
			load(_ss.str());
		}
		void load(std::string const& buf) {
			auto const encoding = declaredXmlEncoding(buf);
			std::string const utf8 = encoding
				? UnicodeUtil::convertToUTF8FromEncoding(buf, *encoding)
				: UnicodeUtil::convertToUTF8(buf);
			if (xml::parseMemory(doc, utf8) != tinyxml2::XML_SUCCESS) {
				throw std::runtime_error(xml::errorStr(doc));
			}
			auto const root = xml::rootElement(doc);
			if (root && xml::localName(root->get()) == "MELODY") {
				melody = root;
			}
		}
	};

	/// Parse str (from XML comment node) for header/value and store cleaned up value in result.
	bool parseComment(std::string const& str, std::string const& header, std::string& result) {
		if (!boost::starts_with(str, header)) return false;
		result = boost::replace_all_copy(
		  boost::trim_left_copy(str.substr(header.size())),
		  "&amp;", "&");
		return true;
	}

	void addNoteToTrack(VocalTrack& vocal, const Note& note) {
		if (note.type == Note::Type::SLEEP) {
			// Skip extra sleep notes
			if (vocal.notes.empty() || vocal.notes.back().type == Note::Type::SLEEP) return;
		}
		else {
			vocal.noteMin = std::min(vocal.noteMin, note.note);
			vocal.noteMax = std::max(vocal.noteMax, note.note);
		}
		vocal.notes.push_back(note);
	}
}

/// Parse header data for Songs screen
void XmlSongParser::xmlParseHeader(Song& song) {
	// Parse notes.xml
	SSDom dom(m_ss);
	// Extract artist and title from XML comments
	{
		xml::CommentSet comments;
		// Comments inside or before root element
		if (dom.melody) {
			comments = xml::childComments(dom.melody->get());
			if (comments.empty()) {
				comments = xml::childComments(dom.doc);
			}
		}
		for (auto const& comment: comments) {
			std::string str = xml::commentText(comment.get());
			trim(str);
			parseComment(str, "Artist:", song.artist) || parseComment(str, "Title:", song.title);
		}
		if (song.title.empty() || song.artist.empty()) throw std::runtime_error("Required header fields missing");
	}

	// Extract tempo
	{
		if (!dom.melody) throw std::runtime_error("Unable to find BPM info");
		auto const& melody = dom.melody->get();
		std::string res = requiredAttribute(melody, "Resolution");
		SongParserUtil::assign(m_bpm, requiredAttribute(melody, "Tempo"));
		if (res == "Semiquaver") {}
		else if (res == "Demisemiquaver") m_bpm *= 2.0f;
		else throw std::runtime_error("Unknown tempo resolution: " + res);
	}
	addBPM(song, 0, m_bpm, 0.0);

	// Read TRACK elements (singer names), if available
	std::string singers;  // Only used for "Together" track
	xml::ElementSet const tracks = xml::childElementsByLocalName(dom.melody->get(), "TRACK");
	if (!song.vocalTracks.empty()) { song.vocalTracks.clear(); }
	for (auto const& trackRef: tracks) {
		auto const& trackNode = trackRef.get();
		std::string name = requiredAttribute(trackNode, "Name");  // "Player1" or "Player2"
		auto const attr = xml::findAttribute(trackNode, "Artist");
		std::string artist = attr.value_or(name);  // Singer name
		if (attr) singers += (singers.empty() ? "" : " & ") + artist;
		song.insertVocalTrack(name, VocalTrack(artist));
	}
	// If no tracks are specified, we can assume that it isn't duet
	if (tracks.empty()) song.insertVocalTrack("Player1", VocalTrack(song.artist));
	else if (tracks.size() > 1) song.insertVocalTrack("Together", VocalTrack(singers.empty() ? _("Together") : singers));
}

/// Parse notes
void XmlSongParser::xmlParse(Song& song) {
	// Parse notes.xml
	SSDom dom(m_ss);

	// Parse each track...
	xml::ElementSet tracks;
	// First try version 1 (MELODY/SENTENCE), fallback to version 2/4 (MELODY/TRACK/SENTENCE).
	if (dom.melody) {
		if (xml::hasChildElementByLocalName(dom.melody->get(), "SENTENCE")) {
			tracks.push_back(*dom.melody);
		} else {
			for (auto const& track : xml::childElementsByLocalName(dom.melody->get(), "TRACK")) {
				if (xml::hasChildElementByLocalName(track.get(), "SENTENCE")) tracks.push_back(track);
			}
		}
	}
	if (tracks.empty()) throw std::runtime_error("No valid tracks or sentences found");
	// Process each vocalTrack separately; use the same XML (version 1) track twice if needed
	unsigned players = clamp<unsigned>(static_cast<unsigned>(song.vocalTracks.size()), 1, 2);  // Don't count "Together" track
	auto vocalIt = song.vocalTracks.begin();
	for (unsigned player = 0; player < players; ++player, ++vocalIt) {
		if (vocalIt == song.vocalTracks.end()) throw std::logic_error("SongParser-xml vocalIt past the end");
		VocalTrack& vocal = vocalIt->second;
		auto const& trackElem = tracks[player % tracks.size()].get();
		std::string sentenceSinger = "Solo 1";  // The default value
		xml::ElementSet const sentences = xml::childElementsByLocalName(trackElem, "SENTENCE");
		unsigned ts = 0;
		for (auto const& sentenceRef: sentences) {
			auto const& sentenceNode = sentenceRef.get();
			// Check if SENTENCE has new attributes
			{
				if (auto const attr = xml::findAttribute(sentenceNode, "Part")) song.songsections.push_back(Song::SongSection(*attr, tsTime(song, ts, 0.0)));
				if (auto const attr = xml::findAttribute(sentenceNode, "Singer")) sentenceSinger = *attr;
			}
			// Begin each sentence with sleep (extras will be purged in addNoteToTrack)
			{
				Note sleep;
				sleep.type = Note::Type::SLEEP;
				sleep.begin = sleep.end = tsTime(song, ts, 0.0);
				addNoteToTrack(vocal, sleep);
			}
			// Notes of a sentence
			xml::ElementSet const notes = xml::childElementsByLocalName(sentenceNode, "NOTE");
			for (auto const& noteRef: notes) {
				Note n = xmlParseNote(song, noteRef.get(), ts);
				if (n.note == 0.0f) continue;
				// Skip sentences that do not belong to current player
				if (player != 0 && sentenceSinger == "Solo 1") continue;
				if (players > 1 && player != 1 && sentenceSinger == "Solo 2") continue;
				// Actually add the note to current player's track...
				addNoteToTrack(vocal, n);
			}  // notes
		}  // sentences
	} // players (vocal tracks)
}

Note XmlSongParser::xmlParseNote(Song& song, tinyxml2::XMLElement const& noteNode, unsigned& ts) {
	Note n;
	std::string lyric = requiredAttribute(noteNode, "Lyric");
	// Pretty print hyphenation
	if (lyric.size() > 0 && lyric[lyric.size() - 1] == '-') {
		if (lyric.size() > 1 && lyric[lyric.size() - 2] == ' ') lyric.erase(lyric.size() - 2);
		else lyric[lyric.size() - 1] = '~';
	}
	else {
		lyric += ' ';
	}
	int note;
	double duration;
	SongParserUtil::assign(note, requiredAttribute(noteNode, "MidiNote"));
	SongParserUtil::assign(duration, requiredAttribute(noteNode, "Duration"));
	if (xml::hasAttribute(noteNode, "FreeStyle")) n.type = Note::Type::FREESTYLE;
	else if (xml::hasAttribute(noteNode, "Bonus")) n.type = Note::Type::GOLDEN;
	else n.type = Note::Type::NORMAL;

	n.begin = tsTime(song, ts, 0.0);
	ts += static_cast<unsigned>(duration);
	n.end = tsTime(song, ts, 0.0);
	n.syllable = lyric;
	n.note = static_cast<float>(note);
	n.notePrev = static_cast<float>(note);

	return n;
}
