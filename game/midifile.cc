#include "midifile.hh"

#include "log.hh"
#include "unicode.hh"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <ios>
#include <iostream>
#include <regex>
#include <stdexcept>
#include <sstream>
#include <string>

#define MIDI_DEBUG_LEVEL 0


/**
 * @short The MidiStream class reads midifile for MidiFileParser.
 */

class MidiStream {
  public:

	/** Constructor.
	 *
	 * Creates MidiStream object that reads given midiFile.
	 *
	 * @param file MidiFile to be read
	 */
	MidiStream(fs::path const& file) {
		std::ifstream ifs(file.string(), std::ios::binary);
#if MIDI_DEBUG_LEVEL > 1
		SpdLogger::debug(LogSystem::MIDI, "Opening file={}", file);
#endif
		f << ifs.rdbuf();
		f.exceptions(std::ios::failbit);
	}

	/// read bytes
	std::string read_bytes(std::streamoff bytes);

	class Riff {
	  public:
		MidiStream& ms;
		std::string name;
		std::ptrdiff_t pos;
		std::ptrdiff_t size;
		std::ptrdiff_t offset;
		Riff(MidiStream& ms);
		~Riff();
		bool has_more_data() const { return offset < size; }
		std::uint8_t read_uint8() { consume(1); return static_cast<std::uint8_t>(ms.f.get()); }
		std::uint16_t read_uint16() { consume(2); return ms.read_uint16(); }
		std::uint32_t read_uint32() { consume(4); return ms.read_uint32(); }
		std::uint32_t read_varlen();
		template <typename T>
		T read(T& value) {
			consume(sizeof(T));
			value = 0;
			for (int i = sizeof(T) - 1; i >= 0; --i)
				value = static_cast<T>(value | (ms.f.get() << (8 * i)));
			return value;
		}
		std::string read_bytes(std::uint32_t count) { consume(count); return ms.read_bytes(count); }
		void ignore(std::streamoff count) { consume(count); ms.f.ignore(count); }
		void seek_back(std::streamoff offset = 1);
	  private:
		void consume(std::streamoff bytes);
	};

private:

	std::stringstream f;
	std::uint16_t read_uint16() { return static_cast<std::uint16_t>(f.get() << 8 | f.get()); }
	std::uint32_t read_uint32() { return static_cast<std::uint32_t>(f.get() << 24 | f.get() << 16 | f.get() << 8 | f.get()); }

};

namespace { bool is_not_alpha(char c) { return (c < 'A' || c > 'Z') && (c < 'a' || c > 'z'); } }

MidiStream::Riff::Riff(MidiStream& ms): ms(ms), name(ms.read_bytes(4)), size(ms.read_uint32()), offset(0) {
	if (std::find_if(name.begin(), name.end(), is_not_alpha) != name.end()) throw std::runtime_error("Invalid RIFF chunk name");
	pos = ms.f.tellg();
}

MidiStream::Riff::~Riff() {
#if MIDI_DEBUG_LEVEL > 0
	
	if (has_more_data()) SpdLogger::warning(LogSystem::MIDI, "Only {} of {} bytes read of RIFF chunk {}", offset, site, name);
#endif
	// Never let this throw (the stream has failbit exceptions enabled): a chunk size larger
	// than the file would otherwise call std::terminate, possibly during stack unwinding.
	try {
		ms.f.clear();
		ms.f.seekg(pos + size);
	} catch (...) {}
}

std::uint32_t MidiStream::Riff::read_varlen() {
	std::uint32_t value = 0;
	size_t a = 0;
	unsigned char c;
	do {
		if (++a > 4) throw std::runtime_error("Too long varlen sequence");
		consume(1);
		c = static_cast<unsigned char>(ms.f.get());
		value = (value << 7) | (c & 0x7F);
	} while (c & 0x80);
	return value;
}

std::string MidiStream::read_bytes(std::streamoff bytes) {
	std::string data;
	for(std::streamoff i=0; i < bytes; ++i) data += static_cast<char>(f.get());
	return data;
}

void MidiStream::Riff::consume(std::streamoff bytes) {
	if (size - offset < bytes) throw std::runtime_error("Read past the end of RIFF chunk " + name);
	ms.f.seekg(pos + offset);
	offset += bytes;
}

void MidiStream::Riff::seek_back(std::streamoff o) {
	if (offset < o) throw std::runtime_error("Seek past the beginning of RIFF chunk " + name);
	offset -= o;
	ms.f.seekg(pos + offset);
}


MidiFileParser::MidiFileParser(fs::path const& name):
  format(0), division(0), ts_last(0)
{
	MidiStream stream(name);
	std::streamoff ntracks = parse_header(stream);
	if (format > 0) {
		// First track is a control track
		read_track(stream);
		--ntracks;
	}
	for (std::streamoff i = 0; i < ntracks; ++i) tracks.push_back(read_track(stream));
	if (tempochanges.empty()) tempochanges.emplace_back(0, defaultTempo);
}

std::uint16_t MidiFileParser::parse_header(MidiStream& stream) {
	MidiStream::Riff riff(stream);
	if (riff.name != "MThd") throw std::runtime_error("Header not found");
	if (riff.read(format) > 1) throw std::runtime_error("Unsupported MIDI format (only 0 and 1 are supported)");
	std::uint16_t ntracks = riff.read_uint16();
	if ((format == 0 && ntracks != 1) || (format == 1 && ntracks < 2)) throw std::runtime_error("Invalid number of tracks");
	riff.read(division);
	if (division & 0x8000) throw std::runtime_error("SMPTE type divisions not supported");
	if (division == 0) throw std::runtime_error("Invalid MIDI division (zero ticks per quarter note)");
#if MIDI_DEBUG_LEVEL > 1
	SpdLogger::debug(LogSystem::MIDI, "Division={}", division);
#endif
	return ntracks;
}

MidiFileParser::Track MidiFileParser::read_track(MidiStream& stream) {
	MidiStream::Riff riff(stream);
	if (riff.name != "MTrk") throw std::runtime_error("Chunk MTrk not found");
	Track track;
	std::uint32_t miditime = 0;
	std::uint8_t runningstatus = 0;
	bool end = false;
	while (!end) {
		miditime += riff.read_varlen();
		std::uint8_t event = riff.read_uint8();

		if (event & 0x80) {
			// Store current status, with exceptions:
			// * Not stored for RealTime Category messages (0xF8..0xFF)
			// * Running status cleared for System Common Category (0xF0..0xF7)
			if (event < 0xF8) runningstatus = (event < 0xF0 ? event : 0);
		} else {
			riff.seek_back();
			if (!runningstatus) throw std::runtime_error("Invalid MIDI file (first MIDI Event of a track wants running status)");
			event = runningstatus;
		}

		if (event == 0xFF) {
			// Meta event
			std::uint8_t type = riff.read_uint8();
			std::string data = riff.read_bytes(riff.read_varlen());
			switch (type) {
			  // 0x00: Sequence Number
			  case 0x01: { // Text Event
				const std::string sect_pfx = "[section ";
				// Lyrics are hidden here, only [text] are orders
				if (data[0] != '[') m_lyric = data;
				else if (!data.compare(0, sect_pfx.length(), sect_pfx)) {// [section verse_1]
					std::string sect_name = data.substr(sect_pfx.length(), data.length()-sect_pfx.length()-1);
					if (sect_name != "big_rock_ending") {
						sect_name = std::regex_replace(UnicodeUtil::toTitle(sect_name), std::regex("_"), " ");
						// replace gtr => guitar
#if MIDI_DEBUG_LEVEL > 2

						SpdLogger::debug(LogSystem::MIDI, "Section={}, at={}s", sect_name, miditime);
#endif
						midisections.push_back(MidiSection(sect_name, get_seconds(miditime)));
					}
					else cmdevents.push_back(std::string(data)); // see songparser-ini.cc: we need to keep the BRE in cmdevents
				}
				else cmdevents.emplace_back(std::string(data));
#if MIDI_DEBUG_LEVEL > 2
				SpdLogger::debug(LogSystem::MIDI, "Text={}", data);
#endif
			  } break;
			  // 0x02: Copyright Notice
			  case 0x03: // Sequence or Track Name
				track.name = data;
#if MIDI_DEBUG_LEVEL > 1
				SpdLogger::debug(LogSystem::MIDI, "Track name={}", data);
#endif
				break;
			  // 0x04: Instrument Name
			  case 0x05: // Lyric Text
				m_lyric = data;
#if MIDI_DEBUG_LEVEL > 2
				SpdLogger::debug(LogSystem::MIDI, "Lyric={}", data);
#endif
				break;
			  // 0x06: Marker Text
			  // 0x07: Cue point
			  // 0x20: MIDI Channel Prefix Assignment
			  case 0x2F: // End of Track
				end = true;
				break;
			  case 0x51: // Tempo Setting
				if (data.size() != 3) throw std::runtime_error("Invalid tempo change event");
				add_tempo_change(miditime, static_cast<std::uint32_t>(static_cast<std::uint8_t>(data[0]) << 16 | static_cast<std::uint8_t>(data[1]) << 8 | static_cast<std::uint8_t>(data[2]))); break;
			  // 0x54: SMPTE Offset
			  case 0x58: // Time Signature
				if (data.size() != 4) throw std::runtime_error("Invalid time signature event");
#if MIDI_DEBUG_LEVEL > 3
				// if none is found "4/4, 24,8" should be assume
				SpdLogger::debug(LogSystem::MIDI, "Time signature={}/{}, {}, {}", int(data[0]), int(data[1]), int(data[2]), int(data[3]));
#endif
				break;
			  // 0x59: Key Signature
			  // 0x7f: Sequencer Specific Event
			  default:
#if MIDI_DEBUG_LEVEL > 1
				SpdLogger::debug(LogSystem::MIDI, "Unhandled meta-even type={} ({} bytes)", int(type), data.size());
#endif
				break;
			}
		} else if (event==0xF0 || event==0xF7) {
			// System exclusive event
			std::uint32_t size = riff.read_varlen();
			riff.ignore(size);
#if MIDI_DEBUG_LEVEL > 1
			SpdLogger::debug(LogSystem::MIDI, "System exclusive event ignored ({} bytes)", size);
#endif
		} else {
			// Midi event
			std::uint8_t arg1 = riff.read_uint8();
			std::uint8_t arg2 = 0;
			auto ev = static_cast<std::uint8_t>(event >> 4);
			switch (ev) {
			case 0x8: case 0x9: case 0xA: case 0xB: case 0xE: arg2 = riff.read_uint8(); break;
			case 0xC: case 0xD: break;  // These only take one argument
			default: throw std::runtime_error("Unknown MIDI event");  // Quite possibly this is impossible, but I am too tired to prove it.
			}
			process_midi_event(track, ev, arg1, arg2, miditime);
		}
	}
	if (miditime > ts_last) ts_last = miditime;
	return track;
}

void MidiFileParser::add_tempo_change(std::uint32_t miditime, std::uint32_t tempo) {
	if (tempo == 0) throw std::runtime_error("Invalid MIDI file (tempo is zero)");
	if (tempochanges.empty()) {
		// Until the first tempo event, the MIDI standard assumes 120 BPM
		if (miditime > 0) tempochanges.emplace_back(0, defaultTempo);
	} else {
		// Ignore duplicate (identical) tempo changes.
		if (tempochanges.back().miditime == miditime && tempochanges.back().value == tempo) return;
		if (tempochanges.back().miditime >= miditime) throw std::runtime_error("Invalid MIDI file (unexpected tempo change)");
	}
#if MIDI_DEBUG_LEVEL > 2
	SpdLogger::debug(LogSystem::MIDI, "Tempo change at miditime={}: {} us/QN {} BPM.", miditime, tempo, 6e7 / tempo);
#endif
	tempochanges.push_back(TempoChange(miditime, tempo));
}

void MidiFileParser::cout_midi_event(std::uint8_t t, std::uint8_t arg1, std::uint8_t arg2, std::uint32_t miditime) {
	std::string ret{fmt::format("MIDI event: {:12}{:12.2f} ", miditime, get_seconds(miditime))};
	switch (t) {
	  case 0x8: fmt::format_to(std::back_inserter(ret), "note-off, pitch={}, velocity={}.", int(arg1), int(arg2)); break;
	  case 0x9: fmt::format_to(std::back_inserter(ret), "note-on, pitch={}, velocity={}.", int(arg1), int(arg2)); break;
	  case 0xA: fmt::format_to(std::back_inserter(ret), "aftertouch, pitch={}, value={}.", int(arg1), int(arg2)); break;
	  case 0xB: fmt::format_to(std::back_inserter(ret), "controller, num={}, value={}.", int(arg1), int(arg2)); break;
	  case 0xC: fmt::format_to(std::back_inserter(ret), "program change, num={}.", int(arg1)); break;
	  case 0xD: fmt::format_to(std::back_inserter(ret), "channel value={}.", int(arg1)); break;
	  case 0xE: fmt::format_to(std::back_inserter(ret), "pitch-bend, value={}.", arg2 << 8 | arg1); break;
	  default: fmt::format_to(std::back_inserter(ret), "UNKNOWN EVENT={:#x}.", int(t)); break;
	}
	SpdLogger::debug(LogSystem::MIDI, ret);
}

std::uint64_t MidiFileParser::get_us(std::uint32_t miditime) {
	if (tempochanges.empty()) return static_cast<std::uint64_t>(defaultTempo) * miditime / division;
	std::uint64_t time = 0;
	auto i = tempochanges.begin();
	// TODO: cache previous
	for (; i + 1 != tempochanges.end() && (i + 1)->miditime < miditime; ++i) {
		time += static_cast<std::uint64_t>(i->value) * ((i + 1)->miditime - i->miditime);
	}
	time += static_cast<std::uint64_t>(i->value) * (miditime - i->miditime);
	return time / division;
}

void MidiFileParser::process_midi_event(Track& track, std::uint8_t t, std::uint8_t arg1, std::uint8_t arg2, std::uint32_t miditime) {
#if MIDI_DEBUG_LEVEL > 3
	cout_midi_event(t, arg1, arg2, miditime);
#endif

	std::vector<Note>& pitch(track.notes[arg1]);
	// common track management
	if (t == 8 || (t == 9 && arg2 == 0)) {
		if (pitch.empty() || pitch.back().end != 0) {
			// Note end event with no corresponding beginning
		} else {
			pitch.back().end = miditime;
		}
	} else {
		pitch.push_back(Note(miditime));
	}
	// special management for lyrics
	if (track.name == "PART VOCALS" || track.name == "PART HARM1" || track.name == "PART HARM2" || track.name == "PART HARM3" ||
	    track.name == "HARM1" || track.name == "HARM2" || track.name == "HARM3") {
		// Discard note effects
		if( arg1 < 20 ) return;
		if (t == 8 || (t == 9 && arg2 == 0)) {
			// end of note (note off or note on with zero velocity)
			if (track.lyrics.empty()) {
				// note end with no lyric note to close (e.g. it was already removed)
			} else if( !m_lyric.empty()  ) {
				// here we should update the last note lyric with the current m_lyric
				track.lyrics.back().lyric = m_lyric;
				// here we should update the last note end time with the miditime
				track.lyrics.back().end = miditime;
			} else {
				if( track.lyrics.back().lyric.empty() ) {
					// bad notes, removing it
					track.lyrics.pop_back();
				}
			}
			m_lyric.clear();
		} else {
			// beginning of note then
			// here we should add a lyric with the start time at miditime
			track.lyrics.push_back(LyricNote("", arg1, miditime, miditime));
		}
	}
}
