#include "common.hh"

#include "game/song.hh"
#include "game/songparser-txt.hh"
#include "game/songparserutil.hh"

#include <fmt/format.h>

#include <cmath>
#include <fstream>

namespace {
    // Real UltraStar TXT content (trimmed), from a representative karaoke song file:
    // BPM 240, GAP 14150ms, so the first note should begin at ~14.15s.
    const std::string TXT_CONTENT =
        "#TITLE:Holiday\n"
        "#ARTIST:Weezer\n"
        "#MP3:Weezer - Holiday.m4a\n"
        "#BPM:240\n"
        "#GAP:14150\n"
        ": 0 2 10 Let's \n"
        ": 3 3 15 go \n"
        "- 37\n"
        ": 40 2 14 You \n"
        "E\n";

    // A compact duet excerpt, structurally modeled on a real multi-singer karaoke file
    // (DUETSINGERP1/P2 tags plus "P 1"/"P 2" blocks).
    const std::string DUET_TXT_CONTENT =
        "#TITLE:Prisoner\n"
        "#ARTIST:Miley Cyrus and Dua Lipa\n"
        "#MP3:Prisoner.mp3\n"
        "#BPM:253.37\n"
        "#GAP:4257.0\n"
        "#DUETSINGERP1:Miley Cyrus\n"
        "#DUETSINGERP2:Dua Lipa\n"
        "P 1\n"
        ": 0 2 5 Pris\n"
        ": 4 2 5 on\n"
        ": 7 5 3 er\n"
        "- 20\n"
        "P 2\n"
        ": 20 2 6 Strung\n"
        ": 24 3 6  out\n"
        "- 40\n"
        "E\n";

    // Makes a Song whose referenced BGMUSIC file actually exists on disk, since TxtSongParser
    // flags PARSERERROR when it doesn't (see missing_audio_file_flags_parser_error below).
    Song makeSongWithAudio(std::string const& mp3Name) {
        auto dir = fs::temp_directory_path() / "performous_txtsongparser_test";
        fs::create_directories(dir);
        std::ofstream(dir / mp3Name, std::ios::binary) << "fake audio data";

        Song song;
        song.path = dir;
        song.filename = dir / "song.txt";
        return song;
    }
}

// This is the scenario the SongParserFactory redesign has to get right: the header pass and the
// notes pass each get a fresh TxtSongParser instance (mirroring what the factory does on reload),
// so the second pass can't rely on any state left over in the first pass's parser object.
TEST(UnitTest_TxtSongParser, two_pass_load_recovers_gap_after_header_only_pass) {
    Song song = makeSongWithAudio("Weezer - Holiday.m4a");

    TxtSongParser(TXT_CONTENT).parse(song);
    ASSERT_EQ(Song::LoadStatus::HEADER, song.loadStatus);
    EXPECT_EQ("Holiday", song.title);
    EXPECT_EQ("Weezer", song.artist);

    // Simulate the factory creating a brand new parser instance for the notes pass.
    TxtSongParser(TXT_CONTENT).parse(song);
    ASSERT_EQ(Song::LoadStatus::FULL, song.loadStatus);

    auto const& notes = song.getVocalTrack(TrackName::VOCAL_LEAD).notes;
    ASSERT_FALSE(notes.empty());
    // GAP:14150 means the first note should begin at ~14.15s, not 0s (which is what it would be if
    // the recovered gap were lost between the two passes).
    EXPECT_NEAR(14.15, notes.front().begin, 0.01);
}

TEST(UnitTest_TxtSongParser, missing_audio_file_flags_parser_error) {
    Song song;
    song.path = fs::temp_directory_path();
    song.filename = song.path / "song.txt"; // music file below is never created on disk

    TxtSongParser(TXT_CONTENT).parse(song);

    EXPECT_EQ(Song::LoadStatus::PARSERERROR, song.loadStatus);
}

TEST(UnitTest_TxtSongParser, duet_singers_are_merged_into_together_track) {
    Song song = makeSongWithAudio("Prisoner.mp3");

    TxtSongParser(DUET_TXT_CONTENT).parse(song);
    TxtSongParser(DUET_TXT_CONTENT).parse(song);
    ASSERT_EQ(Song::LoadStatus::FULL, song.loadStatus);

    ASSERT_TRUE(song.hasDuet());
    auto const& duet = song.getVocalTrack(SongParserUtil::DUET_BOTH);
    // Notes from both P1 and P2 blocks should have been merged into the combined track.
    EXPECT_GE(duet.notes.size(), 4u);
}

TEST(UnitTest_TxtSongParser, loading_the_notes_finds_where_the_lyrics_lines_begin) {
    Song song = makeSongWithAudio("Weezer - Holiday.m4a");

    TxtSongParser(TXT_CONTENT).parse(song);
    TxtSongParser(TXT_CONTENT).parse(song);
    ASSERT_EQ(Song::LoadStatus::FULL, song.loadStatus);

    // Two lines: "Let's go" at the gap, and "You" 40 beats later (BPM 240 in quarter beats: 1/16 s per beat).
    auto const& vocal = song.getVocalTrack(TrackName::VOCAL_LEAD);
    ASSERT_EQ(2u, vocal.lineBegins.size());
    EXPECT_NEAR(14.15, vocal.lineBegins[0], 0.01);
    EXPECT_NEAR(14.15 + 40.0 / 16.0, vocal.lineBegins[1], 0.01);

    song.dropNotes();
    EXPECT_TRUE(song.getVocalTrack(TrackName::VOCAL_LEAD).lineBegins.empty());
}

// Characterization tests of the notes section of a TXT file (TxtSongParser::txtParseNote): each case gives
// the lines that follow the header and what loading them leaves in the song, recorded from the parser as it was
// before it was split into smaller functions.
namespace {
	// BPM 60 in quarter beats: each beat lasts 0.25 s, so beat 4 begins at 1 s
	const std::string NOTES_TEST_HEADER =
		"#TITLE:Notes\n"
		"#ARTIST:Tester\n"
		"#MP3:notes.mp3\n"
		"#BPM:60\n"
		"#GAP:0\n";

	std::string describe(Song const& song) {
		std::string out;
		for (auto const& [name, track]: song.vocalTracks) {
			out += fmt::format("[{} {}..{}]", name, track.noteMin, track.noteMax);
			for (auto const& n: track.notes) {
				out += fmt::format(" {}{:.3f}-{:.3f}/{}/{}'{}'", static_cast<char>(n.type), n.begin, n.end, n.notePrev, n.note, n.syllable);
			}
			out += ' ';
		}
		out += "bpms:";
		for (auto const& bpm: song.m_bpms) out += fmt::format(" {}@{:.3f}+{:.4f}", bpm.ts, bpm.begin, bpm.step);
		if (!song.b0rked.empty()) out += " b0rked: " + song.b0rked;
		return out;
	}

	/// Loads the header, then the notes, of a song made of the test header (or the one given) and these lines
	std::string loadNotes(std::string const& lines, std::string const& header = NOTES_TEST_HEADER) {
		Song song = makeSongWithAudio("notes.mp3");
		try {
			TxtSongParser(header + lines).parse(song);
			TxtSongParser(header + lines).parse(song);
		} catch (SongParserException const& e) {
			return fmt::format("throws at line {}: {}", e.line(), e.what());
		}
		return describe(song);
	}
}

TEST(UnitTest_TxtSongParser, notes_of_each_singing_type) {
	EXPECT_EQ("[Vocals 12..19] :0.000-0.500/17/17'la' *1.000-1.500/19/19'gold' F2.000-2.500/12/12'free' R3.000-3.500/15/15'rap' G4.000-4.500/16/16'grap' bpms: 0@0.000+0.2500", loadNotes(": 0 2 5 la\n* 4 2 7 gold\nF 8 2 0 free\nR 12 2 3 rap\nG 16 2 4 grap\nE\n"));
}

TEST(UnitTest_TxtSongParser, note_syllables) {
	EXPECT_EQ("[Vocals 5..7] :0.000-0.500/5/5'' :1.000-1.500/6/6' two spaces' :2.000-2.500/7/7'x\tTab' bpms: 0@0.000+0.2500", loadNotes(": 0 2 5\n: 4 2 6  two spaces\n: 8 2 7 x\tTab\nE\n"));
}

TEST(UnitTest_TxtSongParser, note_of_zero_length_lasts_one_beat) {
	EXPECT_EQ("[Vocals 5..5] :0.000-0.250/5/5'a' :1.000-1.500/5/5'b' bpms: 0@0.000+0.2500", loadNotes(": 0 0 5 a\n: 4 2 5 b\nE\n"));
}

TEST(UnitTest_TxtSongParser, sleeps_begin_where_the_previous_note_ends) {
	EXPECT_EQ("[Vocals 5..5] :0.500-1.000/5/5'a' -1.000-1.000/0/0'' :2.000-2.500/5/5'b' -2.500-2.500/0/0'' :4.000-4.500/5/5'c' bpms: 0@0.000+0.2500", loadNotes("- 0\n: 2 2 5 a\n- 6\n- 7\n: 8 2 5 b\n- 12 14\n: 16 2 5 c\nE\n"));
}

TEST(UnitTest_TxtSongParser, blank_lines_and_carriage_returns_are_ignored) {
	EXPECT_EQ("[Vocals 5..6] :0.000-0.500/5/5'a' :1.000-1.500/6/6'b' bpms: 0@0.000+0.2500", loadNotes(": 0 2 5 a\r\n\r\n\n: 4 2 6 b\r\nE\r\n"));
}

TEST(UnitTest_TxtSongParser, nothing_is_read_after_the_end_line) {
	EXPECT_EQ("[Vocals 5..5] :0.000-0.500/5/5'a' bpms: 0@0.000+0.2500", loadNotes(": 0 2 5 a\nE\n: 4 2 6 b\n#KEY:value\n"));
}

TEST(UnitTest_TxtSongParser, notes_end_with_the_file_without_an_end_line) {
	EXPECT_EQ("[Vocals 5..6] :0.000-0.500/5/5'a' :1.000-1.500/6/6'b' bpms: 0@0.000+0.2500", loadNotes(": 0 2 5 a\n: 4 2 6 b\n"));
}

TEST(UnitTest_TxtSongParser, bpm_change_in_the_notes) {
	EXPECT_EQ("[Vocals 5..5] :0.000-0.500/5/5'a' :1.500-1.750/5/5'b' bpms: 0@0.000+0.2500 4@1.000+0.1250", loadNotes(": 0 2 5 a\nB 4 120\n: 8 2 5 b\nE\n"));
}

TEST(UnitTest_TxtSongParser, invalid_bpm_lines_throw) {
	EXPECT_EQ("throws at line 7: Invalid BPM line format", loadNotes(": 0 2 5 a\nB x 120\nE\n"));
	EXPECT_EQ("throws at line 7: Invalid BPM line format", loadNotes(": 0 2 5 a\nB -1 120\nE\n"));
	EXPECT_EQ("throws at line 7: Invalid BPM line format", loadNotes(": 0 2 5 a\nB 262145 120\nE\n"));
	EXPECT_EQ("throws at line 7: Invalid BPM line format", loadNotes(": 0 2 5 a\nB 4\nE\n"));
}

TEST(UnitTest_TxtSongParser, player_lines_choose_the_track) {
	EXPECT_EQ("[Both singers 5..8] :0.000-0.500/5/5'one' :1.000-1.500/6/6'two' :2.000-2.500/7/7'both' :3.000-3.500/8/8'one' [Duet singer 6..6] :1.000-1.500/6/6'two' :2.000-2.500/7/7'both' [Vocals 5..8] :0.000-0.500/5/5'one' :2.000-2.500/7/7'both' :3.000-3.500/8/8'one' bpms: 0@0.000+0.2500", loadNotes("P1\n: 0 2 5 one\nP 2\n: 4 2 6 two\nP3\n: 8 2 7 both\nP 1\n: 12 2 8 one\nE\n"));
}

TEST(UnitTest_TxtSongParser, each_player_line_starts_its_timing_again) {
	EXPECT_EQ("[Both singers 5..6] :0.000-0.500/6/6'two' -0.500-0.500/0/0'' :2.000-2.500/5/5'one' [Duet singer 6..6] :0.000-0.500/6/6'two' [Vocals 5..5] :2.000-2.500/5/5'one' bpms: 0@0.000+0.2500", loadNotes("P1\n: 8 2 5 one\nP2\n: 0 2 6 two\nE\n"));
}

// The merged track of a duet: both parts in one, with what the second singer sings over the first shortened or discarded
namespace {
	std::string mergedDuet(std::string const& notes) {
		Song song = makeSongWithAudio("notes.mp3");
		TxtSongParser(NOTES_TEST_HEADER + notes).parse(song);
		TxtSongParser(NOTES_TEST_HEADER + notes).parse(song);
		std::string out;
		for (auto const& n: song.getVocalTrack(SongParserUtil::DUET_BOTH).notes) {
			// In beats of 0.25 s
			if (n.type == Note::Type::SLEEP) out += "| ";
			else out += fmt::format("{}[{:g}-{:g}] ", n.syllable, n.begin * 4.0, n.end * 4.0);
		}
		return out;
	}
}

TEST(UnitTest_TxtSongParser, merged_duet_keeps_the_lines_of_singers_who_take_turns) {
	EXPECT_EQ("a[0-2] b[2-4] | c[8-10] d[10-12] | e[16-18] ", mergedDuet("P1\n: 0 2 5 a\n: 2 2 5 b\n- 5\n: 16 2 5 e\nP2\n: 8 2 6 c\n: 10 2 6 d\nE\n"));
}

TEST(UnitTest_TxtSongParser, merged_duet_has_the_lines_sung_by_both_once) {
	EXPECT_EQ("a[0-2] b[2-4] | c[8-10] ", mergedDuet("P1\n: 0 2 5 a\n: 2 2 5 b\n- 5\n: 8 2 5 c\nP2\n: 0 2 5 a\n: 2 2 5 b\n- 5\n: 8 2 5 c\nE\n"));
}

TEST(UnitTest_TxtSongParser, merged_duet_discards_a_line_sung_over_the_lead) {
	// The same words slightly earlier, as a choir often has them: its first note alone is free, but makes no line
	EXPECT_EQ("a[2-4] b[4-6] c[6-8] ", mergedDuet("P1\n: 2 2 5 a\n: 4 2 5 b\n: 6 2 5 c\nP2\n: 0 2 9 a\n: 3 2 9 b\n: 5 2 9 c\nE\n"));
}

TEST(UnitTest_TxtSongParser, merged_duet_shortens_the_notes_that_overlap_the_edge_of_a_line) {
	// The second singer starts before the lead is done, and is not done when the lead starts again
	EXPECT_EQ("a[0-4] | b[4-7] c[8-12] | d[12-14] ", mergedDuet("P1\n: 0 4 5 a\n- 4\n: 12 2 5 d\nP2\n: 3 4 6 b\n: 8 5 6 c\nE\n"));
}

TEST(UnitTest_TxtSongParser, merged_duet_discards_only_the_overlapping_notes_of_a_mostly_free_line) {
	EXPECT_EQ("a[0-2] b[2-4] c[4-6] | d[7-9] e[9-11] ", mergedDuet("P1\n: 7 2 5 d\n: 9 2 5 e\nP2\n: 0 2 6 a\n: 2 2 6 b\n: 4 2 6 c\n: 7 2 6 x\nE\n"));
}

TEST(UnitTest_TxtSongParser, merged_duet_does_not_double_words_sung_slightly_out_of_step) {
	// The second b fits in the pause before the lead's, but is the same word
	EXPECT_EQ("a[0-2] b[6-8] c[8-10] ", mergedDuet("P1\n: 0 2 5 a\n: 6 2 5 b\n: 8 2 5 c\nP2\n: 0 2 5 a\n: 3 2 5 b\n: 8 2 5 c\nE\n"));
}

TEST(UnitTest_TxtSongParser, merged_duet_puts_an_echo_in_a_pause_of_the_line) {
	EXPECT_EQ("hey[0-2] hey[3-5] you[6-8] ", mergedDuet("P1\n: 0 2 5 hey\n: 6 2 5 you\nP2\n: 3 2 6 hey\nE\n"));
	EXPECT_EQ("a[0-2] echo[3-5] b[6-8] | c[10-12] ", mergedDuet("P1\n: 0 2 5 a\n: 6 2 5 b\n- 8\n: 10 2 5 c\nP2\n: 3 2 6 echo\nE\n"));
}

TEST(UnitTest_TxtSongParser, invalid_player_lines_throw) {
	EXPECT_EQ("throws at line 6: Invalid player info line [too short]: P", loadNotes("P\n: 0 2 5 a\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid player info line [too short]: P ", loadNotes("P \n: 0 2 5 a\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid player info line [malformed]: P 4", loadNotes("P 4\n: 0 2 5 a\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid player info line [malformed]: P  1", loadNotes("P  1\n: 0 2 5 a\nE\n"));
	EXPECT_EQ("throws at line 7: Relative note timing not supported with multiple singers", loadNotes("P1\n: 0 2 5 a\n", NOTES_TEST_HEADER + "#RELATIVE:yes\n"));
}

TEST(UnitTest_TxtSongParser, key_in_the_notes_throws) {
	EXPECT_EQ("throws at line 7: Key found in the middle of notes", loadNotes(": 0 2 5 a\n#TITLE:Again\nE\n"));
}

TEST(UnitTest_TxtSongParser, unknown_note_types_throw) {
	EXPECT_EQ("throws at line 7: Unknown note type", loadNotes(": 0 2 5 a\nX 4 2 5 b\nE\n"));
	EXPECT_EQ("throws at line 7: Unknown note type", loadNotes(": 0 2 5 a\n+ 4 2 5 b\nE\n"));
}

TEST(UnitTest_TxtSongParser, invalid_note_lines_throw) {
	EXPECT_EQ("throws at line 6: Invalid note line format", loadNotes(": a 2 5 x\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid note line format", loadNotes(": -1 2 5 x\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid note line format", loadNotes(": 262145 2 5 x\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid note line format", loadNotes(": 0 -1 5 x\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid note line format", loadNotes(": 0 2049 5 x\nE\n"));
	EXPECT_EQ("throws at line 6: Invalid note line format", loadNotes(": 0 2\nE\n"));
}

TEST(UnitTest_TxtSongParser, longest_note_at_the_last_beat_allowed) {
	EXPECT_EQ("[Vocals 5..5] :65536.000-66048.000/5/5'x' bpms: 0@0.000+0.2500", loadNotes(": 262144 2048 5 x\nE\n"));
}

TEST(UnitTest_TxtSongParser, note_beginning_before_the_previous_one_is_skipped) {
	EXPECT_EQ("[Vocals 5..7] :1.000-1.500/5/5'a' :2.000-2.500/7/7'c' bpms: 0@0.000+0.2500 b0rked: Skipped overlapping notes: a and b.", loadNotes(": 4 2 5 a\n: 0 2 6 b\n: 8 2 7 c\nE\n"));
}

TEST(UnitTest_TxtSongParser, note_beginning_before_the_previous_one_ends_is_kept) {
	EXPECT_EQ("[Vocals 5..6] :0.000-0.250/5/5'a' :0.500-1.000/6/6'b' bpms: 0@0.000+0.2500", loadNotes(": 0 4 5 a\n: 2 2 6 b\nE\n"));
}

TEST(UnitTest_TxtSongParser, first_note_before_the_start_throws) {
	EXPECT_EQ("throws at line 1: The first note has a negative timestamp", loadNotes(": 0 2 5 a\nE\n", "#TITLE:Notes\n#ARTIST:Tester\n#MP3:notes.mp3\n#BPM:60\n#GAP:-1000\n"));
}

TEST(UnitTest_TxtSongParser, relative_timing) {
	EXPECT_EQ("[Vocals 5..8] :0.000-0.500/5/5'a' :1.000-1.500/6/6'b' -1.500-1.500/0/0'' :2.500-3.000/7/7'c' -3.000-3.000/0/0'' :4.000-4.500/8/8'd' bpms: 0@0.000+0.2500", loadNotes(": 0 2 5 a\n: 4 2 6 b\n- 8 10\n: 0 2 7 c\n- 4\n: 2 2 8 d\nE\n", NOTES_TEST_HEADER + "#RELATIVE:yes\n"));
}
