#include "common.hh"

#include "game/configuration.hh"
#include "game/database.hh"
#include "game/fs.hh"
#include "game/song.hh"
#include "game/xml.hh"

#include <nlohmann/json.hpp>

#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

/// The score window sets the current scores of the database after a song; the tests set them here
struct DatabaseTestAccess {
	static void setScore(Database& database, unsigned score) {
		database.scores.clear();
		database.scores.emplace_back(score, input::DevType::VOCALS, "Vocals", "vocals", Color());
	}
};

namespace {
	/// Each test gets a database file in its own folder; the Database saves it again when it goes away
	struct UnitTest_Database: public testing::Test {
		void SetUp() override {
			// Loading merges duplicate songs, which collates their names with game/sorting_ignore from the global config
			config.swap(m_savedConfig);
			ConfigItem ignored(ConfigItem::StringList{"The", "A"});
			ignored.setType("string_list");
			config["game/sorting_ignore"] = ignored;
			// ctest can run the tests in parallel, so each one has its own folder
			m_dir = fs::temp_directory_path() / (std::string("performous_database_") + testing::UnitTest::GetInstance()->current_test_info()->name());
			fs::remove_all(m_dir);
			fs::create_directories(m_dir);
		}
		void TearDown() override {
			config.swap(m_savedConfig);
			std::error_code ec;
			fs::remove_all(m_dir, ec);
		}

		fs::path file() const { return m_dir / "database.xml"; }
		fs::path backup(std::string const& suffix = ".bad") const { return m_dir / ("database.xml" + suffix); }

		static std::string document(std::string const& players, std::string const& songs, std::string const& hiscores) {
			return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<performous>"
				"<players>" + players + "</players>"
				"<songs>" + songs + "</songs>"
				"<hiscores>" + hiscores + "</hiscores>"
				"</performous>\n";
		}
		void write(std::string const& content) const { std::ofstream(file()) << content; }
		static std::string read(fs::path const& path) {
			std::ifstream in(path);
			return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		}

		/// Loads the database file and saves it again, as one start and exit of the game does
		void loadAndSave() const { Database database(file()); }

		/// Counts the elements of the saved file under /performous/<section>/<item>, e.g. how many hiscores are left
		std::size_t countSaved(std::string const& section, std::string const& item, std::optional<std::string_view> text = std::nullopt) const {
			tinyxml2::XMLDocument doc;
			if (xml::loadFile(doc, file().string()) != tinyxml2::XML_SUCCESS)
				throw std::runtime_error(xml::errorStr(doc));
			auto const root = xml::firstChildElement(doc, "performous");
			if (!root) return 0;
			std::size_t count = 0;
			for (auto const& sec : xml::childElements(root->get(), section)) {
				for (auto const& elem : xml::childElements(sec.get(), item)) {
					if (!text) {
						++count;
					} else if (auto const t = xml::getFirstChildText(elem.get()); t && *text == *t) {
						++count;
					}
				}
			}
			return count;
		}

	private:
		Config m_savedConfig;
		fs::path m_dir;
	};

	std::string const players = R"(<player name="Alice" id="10"/><player name="Bob" id="11"/>)";
	std::string const songs = R"(<song id="1" artist="Queen" title="Bohemian Rhapsody"/><song id="2" artist="ABBA" title="Waterloo"/>)";
	std::string const hiscores =
		R"(<hiscore playerid="10" songid="1" track="vocals" level="0">9000</hiscore>)"
		R"(<hiscore playerid="11" songid="2" track="vocals" level="0">7000</hiscore>)";
}

TEST_F(UnitTest_Database, ValidFileKeepsEverythingWithoutABackup) {
	write(document(players, songs, hiscores));
	loadAndSave();
	EXPECT_EQ(countSaved("players", "player"), 2u);
	EXPECT_EQ(countSaved("songs", "song"), 2u);
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
	EXPECT_FALSE(fs::exists(backup()));
}

TEST_F(UnitTest_Database, ScoreAboveTheMaximumDoesNotLoseTheOtherScores) {
	// Loading used to stop at the bad entry, and saving then wrote the file without the scores after it
	write(document(players, songs,
		R"(<hiscore playerid="10" songid="1" track="vocals" level="0">10001</hiscore>)" + hiscores));
	loadAndSave();
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
	EXPECT_EQ(countSaved("hiscores", "hiscore", "10001"), 0u);
}

TEST_F(UnitTest_Database, NonNumericIdDoesNotLoseTheOtherScores) {
	write(document(players, songs,
		R"(<hiscore playerid="abc" songid="1" track="vocals" level="0">8000</hiscore>)" + hiscores));
	loadAndSave();
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
}

TEST_F(UnitTest_Database, BadSongDoesNotLoseTheScores) {
	// The songs are read before the hiscores, so a bad song used to lose every score
	write(document(players, R"(<song id="3" title="No Artist"/>)" + songs, hiscores));
	loadAndSave();
	EXPECT_EQ(countSaved("songs", "song"), 2u);
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
}

TEST_F(UnitTest_Database, BadPlayerDoesNotLoseTheSongsAndScores) {
	write(document(R"(<player id="12"/>)" + players, songs, hiscores));
	loadAndSave();
	EXPECT_EQ(countSaved("players", "player"), 2u);
	EXPECT_EQ(countSaved("songs", "song"), 2u);
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
}

TEST_F(UnitTest_Database, PlayerWithAnEmptyPictureLoads) {
	// <picture/> has no text, which used to be read through a null pointer
	write(document(R"(<player name="Carol" id="12"><picture/></player>)" + players, songs, hiscores));
	loadAndSave();
	EXPECT_EQ(countSaved("players", "player"), 3u);
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
}

TEST_F(UnitTest_Database, BadEntryKeepsACopyOfTheFile) {
	auto const original = document(players, songs,
		R"(<hiscore playerid="10" songid="1" track="vocals" level="0">10001</hiscore>)" + hiscores);
	write(original);
	loadAndSave();
	ASSERT_TRUE(fs::exists(backup()));
	EXPECT_EQ(read(backup()), original);
}

TEST_F(UnitTest_Database, UnreadableFileKeepsACopyOfTheFile) {
	// A file cut short cannot be read at all, and saving then writes an empty database over it
	auto const original = document(players, songs, hiscores).substr(0, 150);
	write(original);
	loadAndSave();
	ASSERT_TRUE(fs::exists(backup()));
	EXPECT_EQ(read(backup()), original);
}

TEST_F(UnitTest_Database, NewBackupDoesNotReplaceAnOlderOne) {
	// The older copy may hold scores that the newer file no longer has
	std::ofstream(backup()) << "older copy";
	auto const original = document(players, songs,
		R"(<hiscore playerid="10" songid="1" track="vocals" level="0">10001</hiscore>)" + hiscores);
	write(original);
	loadAndSave();
	EXPECT_EQ(read(backup()), "older copy");
	ASSERT_TRUE(fs::exists(backup(".bad.1")));
	EXPECT_EQ(read(backup(".bad.1")), original);
}

// No song: there is nothing to look up, so it is an error, but reporting it must not crash the game

TEST_F(UnitTest_Database, HiscoresOfNoSongThrow) {
	write(document(players, songs, hiscores));
	Database database(file());
	EXPECT_THROW(database.getHiscore(SongPtr()), std::logic_error);
	EXPECT_THROW(database.getHiscores(SongPtr()), std::logic_error);
	EXPECT_THAT(database.queryPerSongHiscore(SongPtr()), IsEmpty());
}

TEST_F(UnitTest_Database, AddingNoSongThrows) {
	write(document(players, songs, hiscores));
	Database database(file());
	EXPECT_THROW(database.addSong(SongPtr()), std::logic_error);
}

TEST_F(UnitTest_Database, NoSongReachesNoHiscoreAndSavesNone) {
	config["game/difficulty"] = ConfigItem(static_cast<unsigned short>(0));
	config["game/highscore_minimum"] = ConfigItem(static_cast<unsigned short>(0));
	config["game/highscore_maximum_stored_scores"] = ConfigItem(static_cast<unsigned short>(16));
	write(document(players, songs, hiscores));
	{
		Database database(file());
		DatabaseTestAccess::setScore(database, 9500);
		EXPECT_FALSE(database.reachedHiscore(SongPtr()));
		database.addHiscore(SongPtr());
	}
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 2u);
	{
		// The same score is kept for a real song, so it was the missing song that stopped it
		Database database(file());
		DatabaseTestAccess::setScore(database, 9500);
		auto const song = std::make_shared<Song>(nlohmann::json{{"artist", "Queen"}, {"title", "Bohemian Rhapsody"}});
		EXPECT_TRUE(database.reachedHiscore(song));
		database.addHiscore(song);
	}
	EXPECT_EQ(countSaved("hiscores", "hiscore"), 3u);
}
