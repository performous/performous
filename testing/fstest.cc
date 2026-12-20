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

namespace {
	/// Migrates with XDG_CONFIG_HOME set to home/.config followed by suffix ("" or "/").
	/// The suffix is in each message, as SCOPED_TRACE crashes when its scope ends with MSVC (gtest DLL).
	void expectMigrationOutOfXdgConfigHome(std::string const& suffix) {
		TempDir tmp;
		fs::path const home = tmp.path / "home";
		fs::path const configHome = home / ".config";
		writeOldConfig(configHome);
		fs::path const newConf = home / "Library" / "Preferences" / "Performous";
		fs::create_directories(newConf.parent_path());

		std::string const xdgConfigHome = configHome.string() + suffix;
		migrateConfigDir(oldMacConfigDir(home, xdgConfigHome.c_str()), newConf);

		EXPECT_EQ("<performous/>", readText(newConf / "config.xml")) << "XDG_CONFIG_HOME=" << xdgConfigHome;
		EXPECT_EQ("<players/>", readText(newConf / "players.xml")) << "XDG_CONFIG_HOME=" << xdgConfigHome;
		EXPECT_FALSE(fs::exists(newConf / "otherapp")) << "XDG_CONFIG_HOME=" << xdgConfigHome;
		EXPECT_FALSE(fs::exists(configHome / "performous")) << "XDG_CONFIG_HOME=" << xdgConfigHome;
		EXPECT_EQ("keep me", readText(configHome / "otherapp" / "settings.ini")) << "XDG_CONFIG_HOME=" << xdgConfigHome;
	}
}

TEST(UnitTest_Fs, migrateConfigDir_moves_only_performous_folder_out_of_XDG_CONFIG_HOME) {
	expectMigrationOutOfXdgConfigHome("");
}

TEST(UnitTest_Fs, migrateConfigDir_moves_only_performous_folder_out_of_XDG_CONFIG_HOME_with_a_final_slash) {
	expectMigrationOutOfXdgConfigHome("/");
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
