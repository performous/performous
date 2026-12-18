#include "common.hh"

#include "game/configuration.hh"
#include "game/fs.hh"
#include "game/json.hh"
#include "game/song.hh"
#include "game/songcache.hh"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <vector>

/// A song read back from the song cache must be the song parsed from disk: same header, and the same notes once loaded.
/// And a cached song must be parsed again once anything it was parsed from changes.

namespace {
	using Bytes = std::vector<std::uint8_t>;

	void append(Bytes& out, Bytes const& in) { out.insert(out.end(), in.begin(), in.end()); }
	void append(Bytes& out, std::string const& in) { out.insert(out.end(), in.begin(), in.end()); }
	void appendU32(Bytes& out, std::uint32_t v) { append(out, Bytes{std::uint8_t(v >> 24), std::uint8_t(v >> 16), std::uint8_t(v >> 8), std::uint8_t(v)}); }

	/// A format 0 MIDI file: 120 BPM, one "PART GUITAR" track with five notes over 2.25 seconds
	std::string guitarMidi() {
		Bytes events = {0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20};  // Tempo 120 BPM
		append(events, Bytes{0x00, 0xFF, 0x03, 11});
		append(events, std::string("PART GUITAR"));
		for (int i = 0; i < 5; ++i) {
			append(events, i == 0 ? Bytes{0x00} : Bytes{0x81, 0x70});  // Delta 240 ticks (division 480)
			append(events, Bytes{0x90, 96, 100});
			append(events, Bytes{0x81, 0x70, 0x80, 96, 0});
		}
		append(events, Bytes{0x00, 0xFF, 0x2F, 0x00});
		Bytes file;
		append(file, std::string("MThd"));
		appendU32(file, 6);
		append(file, Bytes{0, 0, 0, 1, 0x01, 0xE0});  // Format 0, one track, 480 ticks per quarter note
		append(file, std::string("MTrk"));
		appendU32(file, static_cast<std::uint32_t>(events.size()));
		append(file, events);
		return std::string(file.begin(), file.end());
	}

	const std::string TXT_DUET =
		"#TITLE:Prisoner\n"
		"#ARTIST:Miley Cyrus and Dua Lipa\n"
		"#MP3:song.mp3\n"
		"#BPM:253.37\n"
		"#GAP:4257\n"
		"#DUETSINGERP1:Miley Cyrus\n"
		"#DUETSINGERP2:Dua Lipa\n"
		"P 1\n"
		": 0 2 5 Pris\n"
		": 4 2 5 on\n"
		"- 20\n"
		"P 2\n"
		": 20 2 6 Strung\n"
		": 24 3 6  out\n"
		"E\n";

	const std::string TXT_SOLO =
		"#TITLE:Holiday\n"
		"#ARTIST:Weezer\n"
		"#MP3:song.mp3\n"
		"#BPM:240\n"
		"#GAP:14150\n"
		": 0 2 10 Let's \n"
		": 3 3 15 go \n"
		"E\n";

	const std::string XML_DUET =
		"<?xml version=\"1.0\"?>\n<!--Artist: A-->\n<!--Title: T-->\n"
		"<MELODY Tempo=\"120\" Resolution=\"Semiquaver\">\n"
		"<TRACK Name=\"Player1\" Artist=\"Alice\"><SENTENCE>"
		"<NOTE MidiNote=\"60\" Duration=\"4\" Lyric=\"la\"/><NOTE MidiNote=\"62\" Duration=\"4\" Lyric=\"la\"/></SENTENCE></TRACK>\n"
		"<TRACK Name=\"Player2\" Artist=\"Bob\"><SENTENCE Singer=\"Solo 2\">"
		"<NOTE MidiNote=\"64\" Duration=\"4\" Lyric=\"lo\"/><NOTE MidiNote=\"65\" Duration=\"4\" Lyric=\"lo\"/></SENTENCE></TRACK>\n"
		"</MELODY>\n";

	const std::string SM =
		"#TITLE:Charlie bit me - auto tuned;\n"
		"#ARTIST:Unknown artist;\n"
		"#MUSIC:song.mp3;\n"
		"#OFFSET:-0.152;\n"
		"#BPMS:0.000=152.000,8.000=160.000;\n"
		"#STOPS:4.000=0.500;\n"
		"#NOTES:\n"
		"     dance-single:\n"
		"     :\n"
		"     Challenge:\n"
		"     7:\n"
		"     0.899,0.844,0.720,0.360,0.288:\n"
		"0010\n0100\n1000\n0100\n0001\n0010\n0100\n1000\n"
		",\n"
		"0010\n1000\n0100\n0001\n0100\n1000\n0100\n0010\n"
		";\n";

	const std::string INI =
		"[song]\n"
		"name = Pinball Wizard\n"
		"artist = The Who\n"
		"delay = 250\n";

	/// What a song's tracks hold, for comparing two loads of the same song
	std::vector<std::string> describeTracks(Song const& s) {
		std::vector<std::string> out;
		for (auto const& [id, track]: s.vocalTracks) {
			std::string d = fmt::format("vocal {} '{}':", id, track.name);
			for (auto const& n: track.notes) d += fmt::format(" {}@{:.4f}", n.syllable, n.begin);
			out.push_back(d);
		}
		for (auto const& [id, track]: s.instrumentTracks) {
			std::string d = fmt::format("instrument {}:", id);
			for (auto const& [pitch, durations]: track.nm) {
				for (auto const& dur: durations) d += fmt::format(" {}@{:.4f}-{:.4f}", pitch, dur.begin, dur.end);
			}
			out.push_back(d);
		}
		for (auto const& [id, difficulties]: s.danceTracks) {
			std::string d = fmt::format("dance {}:", id);
			for (auto const& [difficulty, track]: difficulties) {
				d += fmt::format(" [{}]", static_cast<int>(difficulty));
				for (auto const& n: track.notes) d += fmt::format(" {}@{:.4f}", n.note, n.begin);
			}
			out.push_back(d);
		}
		return out;
	}

	std::map<std::string, fs::path> musicFiles(Song const& s) {
		std::map<std::string, fs::path> out;
		for (auto const& [track, file]: s.music) if (!file.empty()) out[track] = file;
		return out;
	}

	struct UnitTest_SongCache: public testing::Test {
		fs::path dir;  ///< A fresh song folder for each test
		fs::path cacheFile;  ///< songcache.json, outside the song folder (writing it would change the folder's time)
		Config savedConfig;

		void SetUp() override {
			config.swap(savedConfig);
			ConfigItem ignored(ConfigItem::StringList{"The"});  // Song collation reads this
			ignored.setType("string_list");
			config["game/sorting_ignore"] = ignored;
			dir = fs::temp_directory_path() / "performous_songcache_test" / testing::UnitTest::GetInstance()->current_test_info()->name();
			fs::remove_all(dir);
			fs::create_directories(dir);
			cacheFile = fs::path(dir.u8string() + "-cache") / "songcache.json";
			fs::remove_all(cacheFile.parent_path());
			fs::create_directories(cacheFile.parent_path());
		}
		void TearDown() override {
			std::error_code ec;
			fs::remove_all(dir, ec);
			fs::remove_all(cacheFile.parent_path(), ec);
			config.swap(savedConfig);
		}

		fs::path write(std::string const& name, std::string const& content) {
			fs::path const p = dir / name;
			std::ofstream(p, std::ios::binary) << content;
			return p;
		}
		/// Set a file's or folder's modification time an hour back, so that a later change is sure to give another time
		static void backdate(fs::path const& p) { fs::last_write_time(p, fs::last_write_time(p) - std::chrono::hours(1)); }
		static void touch(fs::path const& p) { fs::last_write_time(p, fs::file_time_type::clock::now()); }
		/// The song as the next start reads it from the cache file
		static Song cached(Song const& song) { return Song(nlohmann::json::parse(song.toCacheJson().dump())); }

		/// Parsed from disk and read back from the cache, then both with notes loaded, must be the same song
		void expectSameNotesAfterCache(fs::path const& songFile) {
			Song fresh(dir, songFile);
			Song fromCache = cached(fresh);
			EXPECT_EQ(Song::LoadStatus::HEADER, fromCache.loadStatus);
			EXPECT_EQ(fresh.getVocalTrackNames(), fromCache.getVocalTrackNames()) << "header tracks";
			fresh.loadNotes(false);
			fromCache.loadNotes(false);
			EXPECT_EQ(Song::LoadStatus::FULL, fromCache.loadStatus);
			EXPECT_EQ(describeTracks(fresh), describeTracks(fromCache));
			EXPECT_FALSE(describeTracks(fresh).empty());
			EXPECT_EQ(fresh.beats, fromCache.beats);
			EXPECT_EQ(fresh.stops, fromCache.stops);
		}
	};
}

TEST_F(UnitTest_SongCache, parsed_song_records_modification_times) {
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	Song song(dir, txt);
	EXPECT_NE(0, song.mtime);
	EXPECT_EQ(lastWriteTime(txt), song.mtime);
	EXPECT_EQ(lastWriteTime(dir), song.folderMtime);
	EXPECT_NE(0, song.filesMtime);  // The audio
	EXPECT_EQ(song.filesTime(), song.filesMtime);
	EXPECT_TRUE(song.cacheIsCurrent());
	EXPECT_TRUE(cached(song).cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, header_survives_the_cache) {
	for (auto const* name: {"song.mp3", "instrumental.mp3", "vocals.mp3", "cover.jpg", "bg.jpg", "video.mp4"}) write(name, "x");
	auto const txt = write("song.txt",
		"#TITLE:The Title\n#ARTIST:The Artist\n#EDITION:Edition\n#GENRE:Genre\n#CREATOR:Creator\n"
		"#COVER:cover.jpg\n#BACKGROUND:bg.jpg\n#VIDEO:video.mp4\n#MP3:song.mp3\n#INSTRUMENTAL:instrumental.mp3\n#VOCALS:vocals.mp3\n"
		"#START:1.5\n#END:120000\n#YEAR:1999\n#VIDEOGAP:2.25\n#PREVIEWSTART:42.5\n#LANGUAGE:English\n#PROVIDEDBY:Provider\n"
		"#COMMENT:Comment\n#TAGS:Tag\n#BPM:300\n#GAP:1500\n"
		": 0 2 10 la\nE\n");
	Song fresh(dir, txt);
	Song const song = cached(fresh);
	EXPECT_EQ(fresh.path, song.path);
	EXPECT_EQ(fresh.filename, song.filename);
	EXPECT_EQ(fresh.mtime, song.mtime);
	EXPECT_EQ(fresh.folderMtime, song.folderMtime);
	EXPECT_EQ(Song::Type::TXT, song.type);
	EXPECT_EQ(fresh.title, song.title);
	EXPECT_EQ(fresh.artist, song.artist);
	EXPECT_EQ(fresh.edition, song.edition);
	EXPECT_EQ(fresh.genre, song.genre);
	EXPECT_EQ(fresh.creator, song.creator);
	EXPECT_EQ(fresh.language, song.language);
	EXPECT_EQ(fresh.providedBy, song.providedBy);
	EXPECT_EQ(fresh.comment, song.comment);
	EXPECT_EQ(fresh.tags, song.tags);
	EXPECT_EQ(1999, song.year);
	EXPECT_EQ(fresh.cover, song.cover);
	EXPECT_EQ(fresh.background, song.background);
	EXPECT_EQ(fresh.video, song.video);
	EXPECT_EQ(musicFiles(fresh), musicFiles(song));
	EXPECT_EQ(3u, musicFiles(song).size());
	EXPECT_DOUBLE_EQ(1.5, song.start);
	EXPECT_DOUBLE_EQ(120000, song.end);
	EXPECT_DOUBLE_EQ(2.25, song.videoGap);
	EXPECT_DOUBLE_EQ(42.5, song.preview_start);
	ASSERT_EQ(1u, song.m_bpms.size());
	EXPECT_NEAR(fresh.m_bpms.front().step, song.m_bpms.front().step, 1e-9);
	EXPECT_DOUBLE_EQ(1.5, song.m_bpms.front().begin);  // The gap
	EXPECT_EQ(fresh.collateByTitle, song.collateByTitle);
	EXPECT_EQ(fresh.collateByArtist, song.collateByArtist);
	EXPECT_EQ(Song::LoadStatus::HEADER, song.loadStatus);
}

TEST_F(UnitTest_SongCache, unset_preview_start_stays_unset) {
	// Unset (NaN) lets getPreviewStart() pick its default; read back as 0, previews would start at the beginning.
	write("song.mp3", "audio");
	Song fresh(dir, write("song.txt", TXT_SOLO));
	ASSERT_TRUE(std::isnan(fresh.preview_start));
	EXPECT_TRUE(std::isnan(cached(fresh).preview_start));
}

TEST_F(UnitTest_SongCache, notes_are_not_cached) {
	write("song.mp3", "audio");
	Song song(dir, write("song.txt", TXT_SOLO));
	song.loadNotes(false);
	ASSERT_EQ(Song::LoadStatus::FULL, song.loadStatus);
	Song const fromCache = cached(song);
	EXPECT_EQ(Song::LoadStatus::HEADER, fromCache.loadStatus);
	for (auto const& [id, track]: fromCache.vocalTracks) EXPECT_TRUE(track.notes.empty()) << id;
}

TEST_F(UnitTest_SongCache, txt_duet_loads_the_same_notes_from_cache) {
	write("song.mp3", "audio");
	expectSameNotesAfterCache(write("song.txt", TXT_DUET));
}

TEST_F(UnitTest_SongCache, xml_duet_loads_the_same_notes_from_cache) {
	// The XML notes pass fills the tracks the header pass made, so their ids and names have to come back from the cache.
	expectSameNotesAfterCache(write("notes.xml", XML_DUET));
	Song song = cached(Song(dir, dir / "notes.xml"));
	song.loadNotes(false);
	EXPECT_EQ((std::vector<std::string>{"Player1", "Player2", "Together"}), song.getVocalTrackNames());
	EXPECT_EQ("Alice & Bob", song.getVocalTrack("Together").name);
	EXPECT_FALSE(song.getVocalTrack("Together").notes.empty());
}

TEST_F(UnitTest_SongCache, sm_loads_the_same_notes_from_cache) {
	write("song.mp3", "audio");
	expectSameNotesAfterCache(write("song.sm", SM));
}

TEST_F(UnitTest_SongCache, ini_loads_the_same_notes_from_cache) {
	auto const midi = write("notes.mid", guitarMidi());
	auto const ini = write("song.ini", INI);
	expectSameNotesAfterCache(ini);
	Song const fresh(dir, ini);
	Song const song = cached(fresh);
	EXPECT_EQ(Song::Type::INI, song.type);  // getPreviewStart() uses it
	EXPECT_EQ(midi, song.midifilename);
	EXPECT_EQ(fresh.filesMtime, song.filesMtime);
	EXPECT_NE(0, song.filesMtime);
	EXPECT_TRUE(song.hasGuitars());
	EXPECT_EQ(std::vector<std::string>{TrackName::GUITAR}, (std::vector<std::string>{song.instrumentTracks.begin()->first}));
	EXPECT_TRUE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, txt_song_ignores_a_stray_midi_file) {
	// UltraSinger writes a .mid beside its TXT. Its tracks used to replace the song's vocals, and its tempo the song's BPM.
	write("song.mp3", "audio");
	write("song.mid", guitarMidi());
	Song song(dir, write("song.txt", TXT_SOLO));
	EXPECT_TRUE(song.hasVocals());
	EXPECT_FALSE(song.hasGuitars());
	EXPECT_TRUE(song.instrumentTracks.empty());
	ASSERT_FALSE(song.m_bpms.empty());
	EXPECT_NEAR(15.0 / 240.0, song.m_bpms.front().step, 1e-9);  // #BPM:240, not the MIDI's 120
	Song const fromCache = cached(song);
	EXPECT_TRUE(fromCache.hasVocals());
	EXPECT_FALSE(fromCache.hasGuitars());
}

TEST_F(UnitTest_SongCache, changed_song_file_is_parsed_again) {
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	backdate(txt);
	Song const song = cached(Song(dir, txt));
	ASSERT_TRUE(song.cacheIsCurrent());
	touch(txt);
	EXPECT_FALSE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, file_added_to_song_folder_is_parsed_again) {
	// e.g. a cover: found by guessing files from the folder, which the song file does not record
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	backdate(dir);
	Song const song = cached(Song(dir, txt));
	ASSERT_TRUE(song.cacheIsCurrent());
	write("cover.jpg", "image");
	EXPECT_FALSE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, changed_midi_file_is_parsed_again) {
	auto const midi = write("notes.mid", guitarMidi());
	auto const ini = write("song.ini", INI);
	backdate(midi);
	Song const song = cached(Song(dir, ini));
	ASSERT_TRUE(song.cacheIsCurrent());
	touch(midi);
	EXPECT_FALSE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, song_with_missing_audio_recovers_once_audio_is_added) {
	// Used to stay "Song load status is error" until the cache was cleared
	auto const txt = write("song.txt", TXT_SOLO);
	backdate(dir);
	Song const song = cached(Song(dir, txt));
	ASSERT_EQ(Song::LoadStatus::PARSERERROR, song.loadStatus);
	ASSERT_TRUE(song.cacheIsCurrent());
	write("song.mp3", "audio");
	EXPECT_FALSE(song.cacheIsCurrent());
	EXPECT_EQ(Song::LoadStatus::HEADER, Song(dir, txt).loadStatus);
}

TEST_F(UnitTest_SongCache, song_without_recorded_time_is_never_current) {
	auto const txt = write("song.txt", TXT_SOLO);
	Song const song(nlohmann::json{{"txtFileFolder", dir.u8string()}, {"txtFile", txt.u8string()}, {"title", "T"}, {"artist", "A"}});
	EXPECT_EQ(0, song.mtime);
	EXPECT_FALSE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, deleted_song_is_not_current) {
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	Song const song = cached(Song(dir, txt));
	fs::remove(txt);
	EXPECT_FALSE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, cache_file_round_trip) {
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	auto const xml = write("notes.xml", XML_DUET);
	SongCache::save(cacheFile, nlohmann::json::array({Song(dir, txt).toCacheJson(), Song(dir, xml).toCacheJson()}), nlohmann::json::array());
	EXPECT_FALSE(fs::exists(cacheFile.parent_path() / "songcache.json.tmp"));
	EXPECT_EQ(SongCache::FORMAT_VERSION, readJSON(cacheFile).at("version").get<int>());

	auto const entries = SongCache::load(cacheFile).songs;
	ASSERT_EQ(2u, entries.size());
	ASSERT_EQ(1u, entries.count(txt));
	ASSERT_EQ(1u, entries.count(xml));
	EXPECT_EQ("Holiday", entries.at(txt)->title);
	EXPECT_TRUE(entries.at(txt)->cacheIsCurrent());
	EXPECT_EQ((std::vector<std::string>{"Player1", "Player2", "Together"}), entries.at(xml)->getVocalTrackNames());
}

TEST_F(UnitTest_SongCache, cache_from_another_version_is_discarded) {
	write("song.mp3", "audio");
	auto const entry = Song(dir, write("song.txt", TXT_SOLO)).toCacheJson();
	writeJSON(nlohmann::json{{"version", SongCache::FORMAT_VERSION + 1}, {"songs", nlohmann::json::array({entry})}}, cacheFile);
	EXPECT_TRUE(SongCache::load(cacheFile).songs.empty());
	writeJSON(nlohmann::json::array({entry}), cacheFile);  // The unversioned format of older releases
	EXPECT_TRUE(SongCache::load(cacheFile).songs.empty());
}

TEST_F(UnitTest_SongCache, unreadable_entries_are_skipped) {
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	auto songs = nlohmann::json::array();
	songs.push_back({{"txtFile", 5}});  // Wrong type
	songs.push_back(Song(dir, txt).toCacheJson());
	auto malformed = nlohmann::json::object();  // A vocal track without its name
	malformed["txtFile"] = "/x/y.txt";
	malformed["vocalTracks"] = nlohmann::json::array();
	malformed["vocalTracks"].push_back(nlohmann::json::object({{"id", "Vocals"}}));
	songs.push_back(malformed);
	songs.push_back("not an object");
	songs.push_back({{"title", "No file"}});  // Without a file it can never match a song on disk
	SongCache::save(cacheFile, songs, nlohmann::json::array());
	auto const entries = SongCache::load(cacheFile).songs;
	ASSERT_EQ(1u, entries.size());
	EXPECT_EQ(1u, entries.count(txt));
}

TEST_F(UnitTest_SongCache, missing_or_corrupt_cache_file_is_empty) {
	EXPECT_TRUE(SongCache::load(dir / "missing.json").songs.empty());
	auto const truncated = write("truncated.json", fmt::format("{{\"version\": {}, \"songs\": [{{\"txtFile\": \"/a", SongCache::FORMAT_VERSION));
	EXPECT_TRUE(SongCache::load(truncated).songs.empty());
}

TEST_F(UnitTest_SongCache, changed_file_outside_song_folder_is_parsed_again) {
	// Referenced from another folder, so the song folder's time does not change with it
	fs::path const shared = fs::path(dir.u8string() + "-shared");
	fs::create_directories(shared);
	std::ofstream(shared / "album.mp3") << "audio";
	auto const txt = write("song.txt", "#TITLE:T\n#ARTIST:A\n#MP3:../" + shared.filename().u8string() + "/album.mp3\n#BPM:240\n: 0 2 10 la\nE\n");
	Song const song = cached(Song(dir, txt));
	EXPECT_EQ(Song::LoadStatus::HEADER, song.loadStatus);
	ASSERT_TRUE(song.cacheIsCurrent());
	fs::remove(shared / "album.mp3");
	EXPECT_FALSE(song.cacheIsCurrent());
	EXPECT_EQ(Song::LoadStatus::PARSERERROR, Song(dir, txt).loadStatus);
	fs::remove_all(shared);
}

TEST_F(UnitTest_SongCache, file_replaced_in_place_is_parsed_again) {
	write("song.mp3", "audio");
	auto const cover = write("cover.jpg", "image");
	backdate(cover);
	Song const song = cached(Song(dir, write("song.txt", TXT_SOLO)));
	ASSERT_EQ(cover, song.cover);
	ASSERT_TRUE(song.cacheIsCurrent());
	touch(cover);  // Same name, so the folder is unchanged
	EXPECT_FALSE(song.cacheIsCurrent());
}

TEST_F(UnitTest_SongCache, txt_without_audio_tag_is_broken_even_with_audio_in_folder) {
	// The header must name the audio; audio found in the folder is only mentioned in the log
	write("Artist - Title.mp3", "audio");
	Song const song(dir, write("song.txt", "#TITLE:T\n#ARTIST:A\n#BPM:240\n: 0 2 10 la\nE\n"));
	EXPECT_EQ(Song::LoadStatus::PARSERERROR, song.loadStatus);
	EXPECT_EQ(Song::LoadStatus::PARSERERROR, cached(song).loadStatus);
}

TEST_F(UnitTest_SongCache, rejected_file_is_remembered_until_it_changes) {
	auto const readme = write("readme.txt", "Not a song, but named like one");
	backdate(readme);
	backdate(dir);
	SongCache::Failure const failure{lastWriteTime(readme), lastWriteTime(dir), "line 0: Does not look like a song file"};
	SongCache::save(cacheFile, nlohmann::json::array(), nlohmann::json::array({failure.toJson(readme)}));
	auto const contents = SongCache::load(cacheFile);
	EXPECT_TRUE(contents.songs.empty());
	ASSERT_EQ(1u, contents.failures.count(readme));
	auto const& loaded = contents.failures.at(readme);
	EXPECT_EQ(failure.error, loaded.error);
	EXPECT_TRUE(loaded.isCurrent(readme));
	touch(readme);  // e.g. fixed
	EXPECT_FALSE(loaded.isCurrent(readme));
}

TEST_F(UnitTest_SongCache, rejected_file_is_retried_when_its_folder_changes) {
	// e.g. an INI song whose MIDI file was missing
	auto const ini = write("song.ini", INI);
	backdate(dir);
	SongCache::Failure const failure{lastWriteTime(ini), lastWriteTime(dir), "no notes"};
	ASSERT_TRUE(failure.isCurrent(ini));
	write("notes.mid", guitarMidi());
	EXPECT_FALSE(failure.isCurrent(ini));
}

TEST_F(UnitTest_SongCache, failure_without_recorded_time_is_never_current) {
	auto const readme = write("readme.txt", "x");
	EXPECT_FALSE(SongCache::Failure{}.isCurrent(readme));
}

TEST_F(UnitTest_SongCache, unreadable_failure_entries_are_skipped) {
	auto const readme = write("readme.txt", "x");
	auto failures = nlohmann::json::array();
	failures.push_back(SongCache::Failure{1, 2, "e"}.toJson(readme));
	failures.push_back(nlohmann::json::object({{"file", "/x.txt"}}));  // No times
	failures.push_back(5);
	SongCache::save(cacheFile, nlohmann::json::array(), failures);
	auto const contents = SongCache::load(cacheFile);
	EXPECT_EQ(1u, contents.failures.size());
	EXPECT_EQ(1u, contents.failures.count(readme));
}

#ifndef _WIN32
TEST_F(UnitTest_SongCache, file_name_that_is_not_utf8_does_not_lose_the_cache) {
	// Linux file names are bytes; one in another encoding used to make the whole cache file fail to serialize.
	write("song.mp3", "audio");
	auto const txt = write("song.txt", TXT_SOLO);
	auto songs = nlohmann::json::array();
	songs.push_back(Song(dir, txt).toCacheJson());
	songs.push_back({{"txtFile", "/songs/caf\xE9.txt"}, {"title", "Latin-1"}});
	SongCache::save(cacheFile, songs, nlohmann::json::array());
	auto const entries = SongCache::load(cacheFile).songs;
	EXPECT_EQ(2u, entries.size());
	EXPECT_EQ(1u, entries.count(txt));
}
#endif
