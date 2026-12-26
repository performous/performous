#include "common.hh"

#include "game/midiparser.hh"
#include "game/song.hh"
#include "game/songparserutil.hh"

#include <fmt/format.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// Characterization tests of MidiParser::parseNotes: each case writes a MIDI file, loads its notes into a song
// and compares what the song ends up with to what the parser gave before it was split into smaller functions.

namespace {
	using Bytes = std::vector<std::uint8_t>;

	void append(Bytes& out, Bytes const& in) { out.insert(out.end(), in.begin(), in.end()); }
	void appendU32(Bytes& out, std::uint32_t v) { append(out, Bytes{std::uint8_t(v >> 24), std::uint8_t(v >> 16), std::uint8_t(v >> 8), std::uint8_t(v)}); }

	/// The events of one track, in any order. The file is at 120 BPM with 480 ticks a beat: 960 ticks a second.
	struct Track {
		std::vector<std::pair<std::uint32_t, Bytes>> events;  // Kept in the order given among those at the same time

		explicit Track(std::string const& name = {}) {
			if (!name.empty()) meta(0, 0x03, name);
		}
		Track& event(std::uint32_t time, Bytes const& data) {
			events.emplace_back(time, data);
			return *this;
		}
		Track& meta(std::uint32_t time, std::uint8_t type, std::string const& text) {
			Bytes data{0xFF, type, std::uint8_t(text.size())};
			data.insert(data.end(), text.begin(), text.end());
			return event(time, data);
		}
		Track& note(std::uint32_t begin, std::uint32_t end, std::uint8_t pitch) {
			return event(begin, {0x90, pitch, 0x64}).event(end, {0x80, pitch, 0x00});
		}
		/// A sung note: its lyric comes between the note on and off
		Track& lyric(std::uint32_t begin, std::uint32_t end, std::uint8_t pitch, std::string const& text) {
			return event(begin, {0x90, pitch, 0x64}).meta(begin, 0x05, text).event(end, {0x80, pitch, 0x00});
		}
		Bytes chunk() const {
			auto sorted = events;
			std::stable_sort(sorted.begin(), sorted.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
			Bytes all;
			std::uint32_t last = 0;
			for (auto const& [time, data]: sorted) {
				std::uint32_t delta = time - last;
				last = time;
				Bytes varlen{std::uint8_t(delta & 0x7F)};
				while (delta >>= 7) varlen.insert(varlen.begin(), std::uint8_t(0x80 | (delta & 0x7F)));
				append(all, varlen);
				append(all, data);
			}
			append(all, {0x00, 0xFF, 0x2F, 0x00});  // End of track
			Bytes b{'M', 'T', 'r', 'k'};
			appendU32(b, static_cast<std::uint32_t>(all.size()));
			append(b, all);
			return b;
		}
	};

	/// The tempo track
	Track tempoTrack() {
		return std::move(Track().event(0, {0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20}));
	}

	/// Writes the tracks to a temporary MIDI file, removed on destruction
	struct TmpMidi {
		std::filesystem::path path;
		explicit TmpMidi(std::vector<Track> const& tracks) {
			static std::atomic<unsigned> counter{0};
			path = std::filesystem::temp_directory_path() / ("performous_midiparser_test_" + std::to_string(counter++) + ".mid");
			auto const n = static_cast<std::uint16_t>(tracks.size());
			std::uint8_t const format = n == 1 ? 0 : 1;
			Bytes file{'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, format, std::uint8_t(n >> 8), std::uint8_t(n), 0x01, 0xE0};
			for (auto const& track: tracks) append(file, track.chunk());
			std::ofstream(path, std::ios::binary).write(reinterpret_cast<char const*>(file.data()), static_cast<std::streamsize>(file.size()));
		}
		~TmpMidi() { std::error_code ec; std::filesystem::remove(path, ec); }
	};

	std::string describe(Song const& song) {
		std::string out = fmt::format("beats: {}", song.beats.size());
		if (!song.beats.empty()) out += fmt::format(" {:.3f}..{:.3f}", song.beats.front(), song.beats.back());
		for (auto const& [name, track]: song.instrumentTracks) {
			out += fmt::format(" [{}]", name);
			for (auto const& [pitch, durations]: track.nm) {
				out += fmt::format(" {}:", pitch);
				for (auto const& d: durations) out += fmt::format(" {:.3f}-{:.3f}", d.begin, d.end);
			}
		}
		for (auto const& [name, track]: song.vocalTracks) {
			out += fmt::format(" [{} {}..{}]", name, track.noteMin, track.noteMax);
			for (auto const& n: track.notes) {
				out += fmt::format(" {}{:.3f}-{:.3f}/{}/{}'{}'", static_cast<char>(n.type), n.begin, n.end, n.notePrev, n.note, n.syllable);
			}
		}
		if (song.hasBRE) out += " BRE";
		for (auto const& section: song.songsections) out += fmt::format(" section '{}'@{:.3f}", section.name, section.begin);
		return out;
	}

	std::string loadNotes(std::vector<Track> const& tracks, double start = 0.0) {
		TmpMidi tmp(tracks);
		Song song;
		song.midifilename = tmp.path;
		song.start = start;
		try {
			MidiParser::parseNotes(song);
		} catch (SongParserException const& e) {
			return fmt::format("throws at line {}: {}", e.line(), e.what());
		}
		return describe(song);
	}
}

TEST(UnitTest_MidiParser, instrument_tracks) {
	Track guitar("PART GUITAR");
	guitar.note(0, 480, 96).note(960, 1920, 97).note(960, 1440, 60);
	Track drums("PART DRUMS");
	drums.note(480, 960, 96).note(1440, 1920, 98);
	Track bass("PART BASS");  // Ends before 1 s: left out
	bass.note(0, 480, 96).note(480, 900, 97);
	Track coop("PART GUITAR COOP");
	coop.note(0, 1920, 96);
	Track rhythm("PART RHYTHM");
	rhythm.note(0, 1920, 96);
	Track drum("PART DRUM");
	drum.note(0, 1920, 96);
	EXPECT_EQ("beats: 5 0.000..2.000 [Rhythm guitar] 96: 0.000-2.000 [Guitar] 60: 1.000-1.500 96: 0.000-0.500 97: 1.000-2.000 [Drums] 96: 0.500-1.000 98: 1.500-2.000 [Coop guitar] 96: 0.000-2.000", loadNotes({tempoTrack(), guitar, drums, bass, coop, rhythm}));
	EXPECT_EQ("beats: 5 0.000..2.000 [Drums] 96: 0.000-2.000", loadNotes({tempoTrack(), drum}));
}

TEST(UnitTest_MidiParser, tracks_not_known_are_left_out) {
	Track keys("PART KEYS");
	keys.note(0, 1920, 96);
	Track proKeys("PART REAL_KEYS_X");
	proKeys.note(0, 1920, 96);
	Track other("Other");
	other.note(0, 1920, 96);
	Track gems("T1 GEMS");  // Guitar in old files
	gems.note(0, 1920, 96);
	EXPECT_EQ("beats: 5 0.000..2.000 [Guitar] 96: 0.000-2.000", loadNotes({tempoTrack(), keys, proKeys, other, gems}));
}

TEST(UnitTest_MidiParser, the_only_track_is_guitar) {
	Track only = tempoTrack();
	only.note(0, 1920, 96);
	EXPECT_EQ("beats: 5 0.000..2.000 [Guitar] 96: 0.000-2.000", loadNotes({only}));
}

TEST(UnitTest_MidiParser, instrument_notes_move_with_the_song_start) {
	Track guitar("PART GUITAR");
	guitar.note(0, 480, 96).note(960, 1920, 97);
	EXPECT_EQ("beats: 5 2.000..4.000 [Guitar] 96: 2.000-2.500 97: 3.000-4.000", loadNotes({tempoTrack(), guitar}, 2.0));
}

TEST(UnitTest_MidiParser, instrument_notes_without_an_end_are_left_out) {
	Track guitar("PART GUITAR");
	guitar.note(960, 1920, 97).event(1920, {0x90, 96, 0x64});
	EXPECT_EQ("beats: 5 0.000..2.000 [Guitar] 96: 97: 1.000-2.000", loadNotes({tempoTrack(), guitar}));
	// With the song starting later, the missing end becomes a note that ends before it begins
	EXPECT_EQ("beats: 5 0.500..2.500 [Guitar] 96: 97: 1.500-2.500", loadNotes({tempoTrack(), guitar}, 0.5));
}

TEST(UnitTest_MidiParser, vocals) {
	Track vocals("PART VOCALS");
	vocals.event(0, {0x90, 105, 0x64});  // Phrase
	vocals.lyric(0, 240, 60, "Hel-").lyric(240, 480, 62, "lo").lyric(480, 720, 64, "big").lyric(720, 960, 65, "wor=");
	vocals.lyric(960, 1200, 67, "ld").event(1200, {0x80, 105, 0x00});
	vocals.event(1440, {0x90, 105, 0x64});
	vocals.lyric(1440, 1680, 60, "free#").lyric(1680, 1920, 62, "gold^").lyric(1920, 2160, 64, "talk");
	vocals.event(2160, {0x80, 105, 0x00});
	EXPECT_EQ("beats: 6 0.000..2.500 [Vocals 60..67] :0.000-0.250/60/60'Hel' :0.250-0.500/62/62'lo ' :0.500-0.750/64/64'big ' :0.750-1.000/65/65'wor-' :1.000-1.250/67/67'ld' -1.500-1.500/105/105'' F1.500-1.750/60/60'free ' *1.750-2.000/62/62'gold ' :2.000-2.250/64/64'talk '", loadNotes({tempoTrack(), vocals}));
}

TEST(UnitTest_MidiParser, vocal_slides) {
	Track vocals("PART VOCALS");
	vocals.lyric(0, 240, 60, "go").lyric(480, 720, 64, "+").lyric(960, 1200, 62, "on");
	EXPECT_EQ("beats: 4 0.000..1.500 [Vocals 60..64] :0.000-0.250/60/60'go' +0.250-0.500/60/64'~' :0.500-0.750/64/64'~' :1.000-1.250/62/62'on '", loadNotes({tempoTrack(), vocals}));
	Track first("PART VOCALS");
	first.lyric(0, 240, 64, "+");
	EXPECT_EQ("throws at line 1: The song begins with a slide note", loadNotes({tempoTrack(), first}));
}

TEST(UnitTest_MidiParser, overdrive_solo_and_freestyle_markers) {
	Track vocals("PART VOCALS");
	// Each marker begins with a note, just before it in the file
	vocals.note(0, 240, 116).note(480, 720, 103).note(960, 1200, 124);
	vocals.lyric(0, 240, 60, "one").lyric(480, 720, 62, "two").lyric(960, 1200, 64, "three").lyric(1440, 1680, 65, "four");
	EXPECT_EQ("beats: 5 0.000..2.000 [Vocals 60..65] *0.000-0.250/60/60'one ' *0.500-0.750/62/62'two ' F1.000-1.250/64/64'three ' :1.500-1.750/65/65'four '", loadNotes({tempoTrack(), vocals}));
}

TEST(UnitTest_MidiParser, harmonies) {
	Track harm1("PART HARM1");
	harm1.lyric(0, 480, 60, "a").lyric(480, 960, 62, "b");
	Track harm2("HARM2");
	harm2.lyric(0, 480, 64, "c");
	Track harm3("PART HARM3");
	harm3.lyric(0, 480, 67, "d");
	EXPECT_EQ("beats: 3 0.000..1.000 [Harmonic 1 60..62] :0.000-0.500/60/60'a ' :0.500-1.000/62/62'b ' [Harmonic 2 64..64] :0.000-0.500/64/64'c ' [Harmonic 3 67..67] :0.000-0.500/67/67'd '", loadNotes({tempoTrack(), harm1, harm2, harm3}));
}

TEST(UnitTest_MidiParser, sections_and_big_rock_ending) {
	Track events("EVENTS");
	events.meta(0, 0x01, "[section verse_1]").meta(960, 0x01, "[section big_rock_ending]").meta(1920, 0x01, "[section gtr_solo]");
	events.meta(2400, 0x01, "[end]");
	EXPECT_EQ("beats: 6 0.000..2.500 BRE section 'Verse 1'@0.000 section 'Gtr solo'@2.000", loadNotes({tempoTrack(), events}));
}
