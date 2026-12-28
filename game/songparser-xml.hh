#pragma once

#include "isongparser.hh"
#include "song.hh"

#include <sstream>
#include <string>

namespace pugi { class xml_node; }

/// Parses the SingStar XML song format.
class XmlSongParser : public ISongParser {
public:
	explicit XmlSongParser(std::string content);
	void parse(Song&) override;

	/// 'Magick' to check if the data looks like this format
	static bool check(std::string const& data);

private:
	void xmlParseHeader(Song&);
	void xmlParse(Song&);
	Note xmlParseNote(Song&, pugi::xml_node const& noteNode, unsigned& ts);

	std::stringstream m_ss;
	float m_bpm = 0.0f;
};
