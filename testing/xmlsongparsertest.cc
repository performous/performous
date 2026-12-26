#include "common.hh"

#include "game/fs.hh"
#include "game/song.hh"
#include "game/songparser-xml.hh"

namespace {
	Song makeEmptySong() {
		auto const dir = fs::temp_directory_path() / "performous_xmlsongparser_test";
		fs::create_directories(dir);
		Song song;
		song.path = dir;
		song.filename = dir / "notes.xml";
		return song;
	}

	void parseFull(std::string const& xml, Song& song) {
		XmlSongParser(xml).parse(song);
		ASSERT_EQ(Song::LoadStatus::HEADER, song.loadStatus);
		XmlSongParser(xml).parse(song);
		ASSERT_EQ(Song::LoadStatus::FULL, song.loadStatus);
	}
}

TEST(UnitTest_XmlSongParser, missing_tempo_attribute_is_a_parser_error_not_a_crash) {
	// Used to dereference the null result of get_attribute("Tempo") during the library scan.
	std::string const xml =
		"<?xml version=\"1.0\"?>\n"
		"<!--Artist: a-->\n"
		"<!--Title: b-->\n"
		"<MELODY Resolution=\"Semiquaver\"/>\n";
	Song song;
	EXPECT_THROW(XmlSongParser(xml).parse(song), SongParserException);
}

TEST(UnitTest_XmlSongParser, parses_version_1_song_with_comments_outside_melody) {
	std::string const xml =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!--Artist: Simon &amp; Garfunkel-->\n"
		"<!--Title: Sound of Silence-->\n"
		"<MELODY xmlns=\"http://www.singstargame.com\" Version=\"1\" Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"  <SENTENCE>\n"
		"    <NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"Hel-\"/>\n"
		"    <NOTE MidiNote=\"62\" Duration=\"4\" Lyric=\"lo\" Bonus=\"Yes\"/>\n"
		"    <NOTE MidiNote=\"0\" Duration=\"2\" Lyric=\"\"/>\n"
		"    <NOTE MidiNote=\"64\" Duration=\"4\" Lyric=\"dark &amp; light\" FreeStyle=\"Yes\"/>\n"
		"  </SENTENCE>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Simon & Garfunkel");
	EXPECT_EQ(song.title, "Sound of Silence");
	ASSERT_EQ(song.vocalTracks.count("Player1"), 1u);
	auto const& notes = song.vocalTracks.at("Player1").notes;
	// Leading SLEEP is dropped by addNoteToTrack; MidiNote=0 rest is skipped
	ASSERT_EQ(notes.size(), 3u);
	EXPECT_EQ(notes[0].type, Note::Type::NORMAL);
	EXPECT_EQ(notes[0].syllable, "Hel~");
	EXPECT_FLOAT_EQ(notes[0].note, 60.0f);
	EXPECT_EQ(notes[1].type, Note::Type::GOLDEN);
	EXPECT_EQ(notes[1].syllable, "lo ");
	EXPECT_EQ(notes[2].type, Note::Type::FREESTYLE);
	EXPECT_EQ(notes[2].syllable, "dark & light ");
}

TEST(UnitTest_XmlSongParser, parses_version_2_duet_with_comments_inside_melody) {
	std::string const xml =
		"<?xml version=\"1.0\"?>\n"
		"<MELODY xmlns=\"http://www.singstargame.com\" Version=\"2\" Tempo=\"100\" Resolution=\"Demisemiquaver\">\n"
		"  <!--Artist: Duet Artists-->\n"
		"  <!--Title: Duet Song-->\n"
		"  <TRACK Name=\"Player1\" Artist=\"Alice\">\n"
		"    <SENTENCE Part=\"Verse 1\" Singer=\"Solo 1\">\n"
		"      <NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"One\"/>\n"
		"    </SENTENCE>\n"
		"  </TRACK>\n"
		"  <TRACK Name=\"Player2\" Artist=\"Bob\">\n"
		"    <SENTENCE Part=\"Chorus\" Singer=\"Solo 2\">\n"
		"      <NOTE MidiNote=\"65\" Duration=\"4\" Lyric=\"Two\"/>\n"
		"    </SENTENCE>\n"
		"  </TRACK>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Duet Artists");
	EXPECT_EQ(song.title, "Duet Song");
	ASSERT_EQ(song.vocalTracks.count("Player1"), 1u);
	ASSERT_EQ(song.vocalTracks.count("Player2"), 1u);
	ASSERT_EQ(song.vocalTracks.count("Together"), 1u);
	EXPECT_EQ(song.vocalTracks.at("Player1").name, "Alice");
	EXPECT_EQ(song.vocalTracks.at("Player2").name, "Bob");
	EXPECT_EQ(song.vocalTracks.at("Together").name, "Alice & Bob");
	ASSERT_EQ(song.songsections.size(), 2u);
	EXPECT_EQ(song.songsections[0].name, "Verse 1");
	EXPECT_EQ(song.songsections[1].name, "Chorus");
}

TEST(UnitTest_XmlSongParser, parses_iso_8859_1_declared_encoding) {
	// Latin-1 bytes: 0xF6 = 'ö', 0xE9 = 'é'
	std::string const xml =
		"<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n"
		"<!--Artist: Mot\xF6rhead-->\n"
		"<!--Title: Caf\xE9-->\n"
		"<MELODY Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"  <SENTENCE>\n"
		"    <NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"Ol\xE9\"/>\n"
		"  </SENTENCE>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Mot\xC3\xB6rhead");
	EXPECT_EQ(song.title, "Caf\xC3\xA9");
	auto const& notes = song.vocalTracks.at("Player1").notes;
	ASSERT_EQ(notes.size(), 1u);
	EXPECT_EQ(notes[0].syllable, "Ol\xC3\xA9 ");
}

TEST(UnitTest_XmlSongParser, parses_encoding_alias_via_mime_name) {
	// 'latin1' alias should resolve to ISO-8859-1 via CED MimeEncodingName
	std::string const xml =
		"<?xml version=\"1.0\" encoding='latin1'?>\n"
		"<!--Artist: Bj\xF6rk-->\n"
		"<!--Title: J\xF3ga-->\n"
		"<MELODY Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"  <SENTENCE>\n"
		"    <NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"S\xE9\"/>\n"
		"  </SENTENCE>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Bj\xC3\xB6rk");
	EXPECT_EQ(song.title, "J\xC3\xB3ga");
	auto const& notes = song.vocalTracks.at("Player1").notes;
	ASSERT_EQ(notes.size(), 1u);
	EXPECT_EQ(notes[0].syllable, "S\xC3\xA9 ");
}

TEST(UnitTest_XmlSongParser, parses_utf8_with_bom) {
	std::string const xml =
		"\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!--Artist: Mot\xC3\xB6rhead-->\n"
		"<!--Title: Caf\xC3\xA9-->\n"
		"<MELODY Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"  <SENTENCE>\n"
		"    <NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"Ol\xC3\xA9\"/>\n"
		"  </SENTENCE>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Mot\xC3\xB6rhead");
	EXPECT_EQ(song.title, "Caf\xC3\xA9");
}

TEST(UnitTest_XmlSongParser, malformed_xml_throws_parser_exception) {
	std::string const xml = "<?xml version=\"1.0\"?><MELODY><SENTENCE>";
	Song song = makeEmptySong();
	EXPECT_THROW(XmlSongParser(xml).parse(song), SongParserException);
}

TEST(UnitTest_XmlSongParser, very_long_encoding_attribute_throws_without_stack_overflow) {
	// Near the 100 KB song file limit: must throw SongParserException instead of overflowing the stack
	std::string const xml =
		"<?xml version=\"1.0\" encoding=\"" + std::string(80000, 'a') + "\"?>\n"
		"<MELODY Tempo=\"120\" Resolution=\"Semiquaver\"/>\n";
	Song song = makeEmptySong();
	EXPECT_THROW(XmlSongParser(xml).parse(song), SongParserException);
}

TEST(UnitTest_XmlSongParser, undeclared_encoding_is_utf8) {
	std::string const xml =
		"<?xml version=\"1.0\"?>\n"
		"<!-- Artist: Mot\xC3\xB6rhead -->\n"
		"<!-- Title: Song -->\n"
		"<MELODY Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"<SENTENCE>\n"
		"<NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"la\"/>\n"
		"</SENTENCE>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Mot\xC3\xB6rhead");
}

TEST(UnitTest_XmlSongParser, declared_utf8_with_latin1_bytes_is_repaired) {
	// Declares UTF-8, but actually contains Latin-1 bytes both in the header and past byte 100 in the lyrics
	std::string const xml =
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!--Artist: Mot\xF6rhead-->\n"
		"<!--Title: Caf\xE9-->\n"
		"<MELODY xmlns=\"http://www.singstargame.com\" Version=\"1\" Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"  <SENTENCE>\n"
		"    <NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"Ol\xE9\"/>\n"
		"  </SENTENCE>\n"
		"</MELODY>\n";
	Song song = makeEmptySong();
	ASSERT_NO_FATAL_FAILURE(parseFull(xml, song));
	EXPECT_EQ(song.artist, "Mot\xC3\xB6rhead");
	EXPECT_EQ(song.title, "Caf\xC3\xA9");
	auto const& notes = song.vocalTracks.at("Player1").notes;
	ASSERT_EQ(notes.size(), 1u);
	EXPECT_EQ(notes[0].syllable, "Ol\xC3\xA9 ");
}