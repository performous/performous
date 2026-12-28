#include "songparser-xml.hh"

#include "i18n.hh"
#include "songparserutil.hh"
#include "unicode.hh"
#include "util.hh"
#include "xml.hh"

#include <boost/algorithm/string.hpp>
#include <fmt/format.h>

#include <optional>
#include <stdexcept>
#include <string_view>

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
	std::string requiredAttribute(pugi::xml_node const& elem, std::string const& name) {
		if (auto const attr = xml::findAttribute(elem, name)) {
			return *attr;
		}
		throw std::runtime_error("Missing XML attribute " + name + " in element " + xml::name(elem));
	}

	/// Extract the stated encoding attribute from an XML declaration (e.g. <?xml version="1.0" encoding="ISO-8859-1"?>), if present.
	std::optional<std::string> declaredXmlEncoding(std::string_view sv) {
		auto const end = sv.find("?>");
		if (end == std::string_view::npos) {
			return std::nullopt;
		}
		pugi::xml_document declDoc;
		if (!xml::loadString(declDoc, sv.substr(0, end + 2), pugi::parse_minimal | pugi::parse_declaration | pugi::parse_fragment)) {
			return std::nullopt;
		}
		auto const decl = declDoc.first_child();
		if (decl.type() != pugi::node_declaration) {
			return std::nullopt;
		}
		return xml::findAttribute(decl, "encoding");
	}

	struct SSDom {
		pugi::xml_document doc;
		pugi::xml_node melody;

		explicit SSDom(std::stringstream const& _ss) {
			load(_ss.str());
		}
		void load(std::string const& buf) {
			auto encoding = declaredXmlEncoding(buf);
			// XML is UTF-8 unless it declares otherwise: guess only if the file is not valid UTF-8
			if (!encoding && isText(buf, 1024)) {
				encoding = "UTF-8";
			}
			std::string const utf8 = encoding
				? UnicodeUtil::convertToUTF8FromEncoding(buf, *encoding)
				: UnicodeUtil::convertToUTF8(buf);
			auto const result = xml::loadString(doc, utf8, pugi::parse_default | pugi::parse_comments);
			if (!result) {
				throw std::runtime_error(xml::parseError(result));
			}
			auto const root = doc.document_element();
			if (root && xml::localName(root) == "MELODY") {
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
		xml::NodeSet comments;
		// Comments inside or before root element
		if (dom.melody) {
			comments = xml::childComments(dom.melody);
		}
		if (comments.empty()) {
			comments = xml::childComments(dom.doc);
		}
		for (auto const& node: comments) {
			std::string str = xml::commentText(node);
			trim(str);
			parseComment(str, "Artist:", song.artist) || parseComment(str, "Title:", song.title);
		}
		if (song.title.empty() || song.artist.empty()) {
			throw std::runtime_error("Required header fields missing");
		}
	}

	// Extract tempo
	{
		if (!dom.melody) {
			throw std::runtime_error("Unable to find BPM info");
		}
		std::string const res = requiredAttribute(dom.melody, "Resolution");
		SongParserUtil::assign(m_bpm, requiredAttribute(dom.melody, "Tempo"));
		if (res == "Semiquaver") {
		}
		else if (res == "Demisemiquaver") {
			m_bpm *= 2.0f;
		}
		else {
			throw std::runtime_error("Unknown tempo resolution: " + res);
		}
	}
	addBPM(song, 0, m_bpm, 0.0);

	// Read TRACK elements (singer names), if available
	std::string singers;  // Only used for "Together" track
	auto const tracks = xml::childElementsByLocalName(dom.melody, "TRACK");
	if (!song.vocalTracks.empty()) {
		song.vocalTracks.clear();
	}
	for (auto const& trackNode: tracks) {
		std::string const name = requiredAttribute(trackNode, "Name");  // "Player1" or "Player2"
		auto const attr = xml::findAttribute(trackNode, "Artist");
		std::string const artist = attr.value_or(name);  // Singer name
		if (attr) {
			singers += (singers.empty() ? "" : " & ") + artist;
		}
		song.insertVocalTrack(name, VocalTrack(artist));
	}
	// If no tracks are specified, we can assume that it isn't duet
	if (tracks.empty()) {
		song.insertVocalTrack("Player1", VocalTrack(song.artist));
	}
	else if (tracks.size() > 1) {
		song.insertVocalTrack("Together", VocalTrack(singers.empty() ? _("Together") : singers));
	}
}

/// Parse notes
void XmlSongParser::xmlParse(Song& song) {
	// Parse notes.xml
	SSDom dom(m_ss);

	// Parse each track...
	xml::NodeSet tracks;
	// First try version 1 (MELODY/SENTENCE), fallback to version 2/4 (MELODY/TRACK/SENTENCE).
	if (dom.melody && xml::hasChildElementByLocalName(dom.melody, "SENTENCE")) {
		tracks.push_back(dom.melody);
	}
	else if (dom.melody) {
		for (auto const& trackNode: xml::childElementsByLocalName(dom.melody, "TRACK")) {
			if (xml::hasChildElementByLocalName(trackNode, "SENTENCE")) {
				tracks.push_back(trackNode);
			}
		}
	}
	if (tracks.empty()) {
		throw std::runtime_error("No valid tracks or sentences found");
	}
	// Process each vocalTrack separately; use the same XML (version 1) track twice if needed
	unsigned const players = clamp<unsigned>(static_cast<unsigned>(song.vocalTracks.size()), 1, 2);  // Don't count "Together" track
	auto vocalIt = song.vocalTracks.begin();
	for (unsigned player = 0; player < players; ++player, ++vocalIt) {
		if (vocalIt == song.vocalTracks.end()) {
			throw std::logic_error("SongParser-xml vocalIt past the end");
		}
		VocalTrack& vocal = vocalIt->second;
		auto const& trackElem = tracks[player % tracks.size()];
		std::string sentenceSinger = "Solo 1";  // The default value
		auto const sentences = xml::childElementsByLocalName(trackElem, "SENTENCE");
		unsigned ts = 0;
		for (auto const& sentenceNode: sentences) {
			// Check if SENTENCE has new attributes
			{
				if (auto const attr = xml::findAttribute(sentenceNode, "Part")) {
					song.songsections.push_back(Song::SongSection(*attr, tsTime(song, ts, 0.0)));
				}
				if (auto const attr = xml::findAttribute(sentenceNode, "Singer")) {
					sentenceSinger = *attr;
				}
			}
			// Begin each sentence with sleep (extras will be purged in addNoteToTrack)
			{
				Note sleep;
				sleep.type = Note::Type::SLEEP;
				sleep.begin = sleep.end = tsTime(song, ts, 0.0);
				addNoteToTrack(vocal, sleep);
			}
			// Notes of a sentence
			for (auto const& noteNode: xml::childElementsByLocalName(sentenceNode, "NOTE")) {
				Note n = xmlParseNote(song, noteNode, ts);
				if (n.note == 0.0f) {
					continue;
				}
				// Skip sentences that do not belong to current player
				if (player != 0 && sentenceSinger == "Solo 1") {
					continue;
				}
				if (players > 1 && player != 1 && sentenceSinger == "Solo 2") {
					continue;
				}
				// Actually add the note to current player's track...
				addNoteToTrack(vocal, n);
			}  // notes
		}  // sentences
	} // players (vocal tracks)
}

Note XmlSongParser::xmlParseNote(Song& song, pugi::xml_node const& noteNode, unsigned& ts) {
	Note n;
	std::string lyric = requiredAttribute(noteNode, "Lyric");
	// Pretty print hyphenation
	if (lyric.size() > 0 && lyric[lyric.size() - 1] == '-') {
		if (lyric.size() > 1 && lyric[lyric.size() - 2] == ' ') {
			lyric.erase(lyric.size() - 2);
		}
		else {
			lyric[lyric.size() - 1] = '~';
		}
	}
	else {
		lyric += ' ';
	}
	int note = 0;
	double duration = 0.0;
	SongParserUtil::assign(note, requiredAttribute(noteNode, "MidiNote"));
	SongParserUtil::assign(duration, requiredAttribute(noteNode, "Duration"));
	if (xml::hasAttribute(noteNode, "FreeStyle")) {
		n.type = Note::Type::FREESTYLE;
	}
	else if (xml::hasAttribute(noteNode, "Bonus")) {
		n.type = Note::Type::GOLDEN;
	}
	else {
		n.type = Note::Type::NORMAL;
	}

	n.begin = tsTime(song, ts, 0.0);
	ts += static_cast<unsigned>(duration);
	n.end = tsTime(song, ts, 0.0);
	n.syllable = lyric;
	n.note = static_cast<float>(note);
	n.notePrev = static_cast<float>(note);

	return n;
}
