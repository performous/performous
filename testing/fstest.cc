#include "common.hh"

#include "game/fs.hh"

#include <fstream>
#include <random>
#include <string>

namespace {
	/// A folder of its own under the system's temporary folder, removed with everything in it at the end of the test.
	struct TempDir {
		fs::path path;
		TempDir() {
			std::random_device rd;
			path = fs::temp_directory_path() / ("performous-fstest-" + std::to_string(rd()) + std::to_string(rd()));
			fs::create_directories(path);
		}
		~TempDir() {
			std::error_code ec;
			fs::remove_all(path, ec);
		}
	};

	void writeFile(fs::path const& path, std::string const& content) {
		fs::create_directories(path.parent_path());
		std::ofstream(path) << content;
	}

	std::string readText(fs::path const& path) {
		std::ifstream f(path);
		return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
	}

	/// The configuration that older macOS versions left in ~/.config/performous (or XDG_CONFIG_HOME/performous),
	/// next to another application's configuration that must survive the migration.
	void writeOldConfig(fs::path const& configHome) {
		writeFile(configHome / "performous" / "config.xml", "<performous/>");
		writeFile(configHome / "performous" / "players.xml", "<players/>");
		writeFile(configHome / "otherapp" / "settings.ini", "keep me");
	}
}

TEST(UnitTest_Fs, oldMacConfigDir_without_XDG_CONFIG_HOME_is_performous_folder_of_dot_config) {
	EXPECT_EQ(fs::path("/Users/me/.config/performous"), oldMacConfigDir("/Users/me", nullptr));
	EXPECT_EQ(fs::path("/Users/me/.config/performous"), oldMacConfigDir("/Users/me", ""));
}

TEST(UnitTest_Fs, oldMacConfigDir_with_XDG_CONFIG_HOME_is_its_performous_folder_not_the_whole_folder) {
	EXPECT_EQ(fs::path("/Users/me/.config/performous"), oldMacConfigDir("/Users/me", "/Users/me/.config"));
	EXPECT_EQ(fs::path("/Users/me/.config/performous"), oldMacConfigDir("/Users/me", "/Users/me/.config/"));
	EXPECT_EQ(fs::path("/elsewhere/conf/performous"), oldMacConfigDir("/Users/me", "/elsewhere/conf"));
}

TEST(UnitTest_Fs, copyDirectoryRecursively_copies_into_destination) {
	TempDir tmp;
	writeFile(tmp.path / "src" / "a.xml", "a");
	writeFile(tmp.path / "src" / "sub" / "b.xml", "b");

	copyDirectoryRecursively(tmp.path / "src", tmp.path / "dst");

	EXPECT_EQ("a", readText(tmp.path / "dst" / "a.xml"));
	EXPECT_EQ("b", readText(tmp.path / "dst" / "sub" / "b.xml"));
	EXPECT_EQ("a", readText(tmp.path / "src" / "a.xml"));
}

TEST(UnitTest_Fs, copyDirectoryRecursively_copies_into_destination_when_source_ends_with_a_slash) {
	TempDir tmp;
	writeFile(tmp.path / "src" / "a.xml", "a");
	writeFile(tmp.path / "src" / "sub" / "b.xml", "b");

	copyDirectoryRecursively(fs::path((tmp.path / "src").string() + "/"), tmp.path / "dst");

	EXPECT_EQ("a", readText(tmp.path / "dst" / "a.xml"));
	EXPECT_EQ("b", readText(tmp.path / "dst" / "sub" / "b.xml"));
}

TEST(UnitTest_Fs, copyDirectoryRecursively_throws_when_source_is_missing) {
	TempDir tmp;
	EXPECT_THROW(copyDirectoryRecursively(tmp.path / "missing", tmp.path / "dst"), std::runtime_error);
}

TEST(UnitTest_Fs, migrateConfigDir_moves_only_performous_folder_out_of_XDG_CONFIG_HOME) {
	for (std::string const suffix: {"", "/"}) {
		SCOPED_TRACE("XDG_CONFIG_HOME ends with '" + suffix + "'");
		TempDir tmp;
		fs::path const home = tmp.path / "home";
		fs::path const configHome = home / ".config";
		writeOldConfig(configHome);
		fs::path const newConf = home / "Library" / "Preferences" / "Performous";
		fs::create_directories(newConf.parent_path());

		fs::path const oldConf = oldMacConfigDir(home, (configHome.string() + suffix).c_str());
		migrateConfigDir(oldConf, newConf);

		EXPECT_EQ("<performous/>", readText(newConf / "config.xml"));
		EXPECT_EQ("<players/>", readText(newConf / "players.xml"));
		EXPECT_FALSE(fs::exists(newConf / "otherapp"));
		EXPECT_FALSE(fs::exists(configHome / "performous"));
		EXPECT_EQ("keep me", readText(configHome / "otherapp" / "settings.ini"));
	}
}

TEST(UnitTest_Fs, migrateConfigDir_moves_dot_config_performous_without_XDG_CONFIG_HOME) {
	TempDir tmp;
	fs::path const home = tmp.path / "home";
	writeOldConfig(home / ".config");
	fs::path const newConf = home / "Library" / "Preferences" / "Performous";
	fs::create_directories(newConf.parent_path());

	migrateConfigDir(oldMacConfigDir(home, nullptr), newConf);

	EXPECT_EQ("<performous/>", readText(newConf / "config.xml"));
	EXPECT_FALSE(fs::exists(home / ".config" / "performous"));
	EXPECT_EQ("keep me", readText(home / ".config" / "otherapp" / "settings.ini"));
}
