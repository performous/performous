#include "common.hh"

#include "game/configuration.hh"
#include "game/libxml++.hh"
#include "game/song.hh"
#include "game/songitems.hh"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <vector>

namespace {
	/// SongItems collates artist and title with game/sorting_ignore from the global config, so each test sets its own
	struct UnitTest_SongItems: public testing::Test {
		void SetUp() override {
			config.swap(m_savedConfig);
			ConfigItem ignored(ConfigItem::StringList{"The", "A", "La"});
			ignored.setType("string_list");
			config["game/sorting_ignore"] = ignored;
		}
		void TearDown() override {
			config.swap(m_savedConfig);
		}

		/// A song as the song scan builds it from the cache
		static std::shared_ptr<Song> makeSong(std::string const& artist, std::string const& title) {
			return std::make_shared<Song>(nlohmann::json{{"artist", artist}, {"title", title}});
		}

		/// Saves the items and loads them into a fresh list, as closing and starting the game does
		static SongItems restart(SongItems& items) {
			xmlpp::Document doc;
			auto* root = doc.create_root_node("songs");
			items.save(root);
			SongItems reloaded;
			reloaded.load(root->find("song"));
			return reloaded;
		}

		/// Starts the game the given number of times with the same songs on disk, and returns the id of the first song each time
		static std::vector<SongId> idsOverRestarts(std::vector<std::shared_ptr<Song>> const& songs, unsigned restarts, SongItems& items) {
			std::vector<SongId> ids;
			for (unsigned i = 0; i <= restarts; ++i) {
				if (i > 0) items = restart(items);
				for (auto const& song: songs) items.addSong(makeSong(song->artist, song->title));
				ids.push_back(items.lookup(*songs.front()).value_or(~0u));
			}
			return ids;
		}

	private:
		Config m_savedConfig;
	};
}

// addSong and lookup

TEST_F(UnitTest_SongItems, AddingTheSameSongTwiceKeepsOneItem) {
	SongItems items;
	auto const song = makeSong("Queen", "Bohemian Rhapsody");
	items.addSong(song);
	items.addSong(makeSong("Queen", "Bohemian Rhapsody"));
	EXPECT_EQ(items.size(), 1u);
	EXPECT_EQ(items.lookup(*song), std::optional<SongId>(0));
}

TEST_F(UnitTest_SongItems, LookupIgnoresCase) {
	SongItems items;
	items.addSong(makeSong("Queen", "Bohemian Rhapsody"));
	EXPECT_TRUE(items.lookup(*makeSong("QUEEN", "bohemian rhapsody")).has_value());
}

TEST_F(UnitTest_SongItems, LookupOfAnUnknownSongFindsNothing) {
	SongItems items;
	items.addSong(makeSong("Queen", "Bohemian Rhapsody"));
	EXPECT_FALSE(items.lookup(*makeSong("Queen", "Radio Ga Ga")).has_value());
	EXPECT_FALSE(items.lookup(std::shared_ptr<Song>()).has_value());
}

TEST_F(UnitTest_SongItems, DifferentSongsGetDifferentIds) {
	SongItems items;
	auto const first = makeSong("Queen", "Bohemian Rhapsody");
	auto const second = makeSong("Queen", "Radio Ga Ga");
	items.addSong(first);
	items.addSong(second);
	EXPECT_EQ(items.size(), 2u);
	EXPECT_NE(items.lookup(*first), items.lookup(*second));
}

TEST_F(UnitTest_SongItems, GetSongIdAndGetSongFindTheAddedSong) {
	SongItems items;
	auto const song = makeSong("Queen", "Bohemian Rhapsody");
	items.addSong(song);
	auto const id = items.getSongId(song);
	EXPECT_EQ(items.getSong(id), song);
	EXPECT_EQ(items.getSong(id + 1), nullptr);
	EXPECT_THROW(items.getSongId(makeSong("Queen", "Bohemian Rhapsody")), std::logic_error);
}

TEST_F(UnitTest_SongItems, LookupByIdGivesArtistAndTitle) {
	SongItems items;
	auto const id = items.addSongItem("Queen", "Bohemian Rhapsody");
	EXPECT_EQ(items.lookup(id), std::optional<std::string>("Queen - Bohemian Rhapsody"));
	EXPECT_FALSE(items.lookup(id + 1).has_value());
}

// addSongItem

TEST_F(UnitTest_SongItems, AddSongItemGivesATakenIdANewOne) {
	SongItems items;
	EXPECT_EQ(items.addSongItem("Queen", "Bohemian Rhapsody", false, 5), 5u);
	EXPECT_EQ(items.addSongItem("Queen", "Radio Ga Ga", false, 5), 6u);
	EXPECT_EQ(items.size(), 2u);
}

TEST_F(UnitTest_SongItems, AddSongItemStoresTheSortingForm) {
	SongItems items;
	auto const id = items.addSongItem("The Beatles", "Yesterday");
	EXPECT_EQ(items.lookup(id), std::optional<std::string>("Beatles,The - Yesterday"));
}

// save and load

TEST_F(UnitTest_SongItems, SavedItemsLoadBackTheSame) {
	SongItems saved;
	saved.addSongItem("Queen", "Bohemian Rhapsody", false, 3);
	saved.addSongItem("Queen", "Radio Ga Ga", true, 8);
	auto const loaded = restart(saved);
	EXPECT_EQ(loaded.size(), 2u);
	EXPECT_EQ(loaded.lookup(SongId{3}), std::optional<std::string>("Queen - Bohemian Rhapsody"));
	EXPECT_EQ(loaded.lookup(SongId{8}), std::optional<std::string>("Queen - Radio Ga Ga"));
}

TEST_F(UnitTest_SongItems, SavedBrokenFlagLoadsBack) {
	SongItems saved;
	saved.addSongItem("Queen", "Radio Ga Ga", true, 8);
	auto loaded = restart(saved);
	auto const song = makeSong("Queen", "Radio Ga Ga");
	loaded.addSong(song);
	EXPECT_TRUE(song->isBroken());
}

TEST_F(UnitTest_SongItems, LoadRefusesASongWithoutId) {
	xmlpp::DomParser parser;
	parser.parse_memory(R"(<songs><song artist="Queen" title="Radio Ga Ga"/></songs>)");
	SongItems items;
	EXPECT_THROW(items.load(parser.get_document()->get_root_node()->find("song")), SongItemsException);
}

TEST_F(UnitTest_SongItems, DISABLED_LoadKeepsTheSavedSortingForm) {
	// Disabled until the fix for #992: load() sorts the saved "A Team,The" a second time, into "Team,The,A"
	xmlpp::DomParser parser;
	parser.parse_memory(R"(<songs><song id="4" artist="Ed Sheeran" title="A Team,The"/></songs>)");
	SongItems items;
	items.load(parser.get_document()->get_root_node()->find("song"));
	EXPECT_EQ(items.lookup(SongId{4}), std::optional<std::string>("Ed Sheeran - A Team,The"));
	EXPECT_EQ(items.lookup(*makeSong("Ed Sheeran", "The A Team")), std::optional<SongId>(4));
}

// Restarts: a song must keep the id its hiscores are saved under (#992)
// The tests marked DISABLED_ fail today: each start loads the saved sorting form and sorts it a second time,
// so a title or artist that starts with two words of game/sorting_ignore no longer matches its song.
// The fix for #992 enables them.

TEST_F(UnitTest_SongItems, PlainSongKeepsItsIdAcrossRestarts) {
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("Queen", "Bohemian Rhapsody")}, 3, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, SongWithOneIgnoredWordKeepsItsIdAcrossRestarts) {
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("The Beatles", "Yesterday")}, 3, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, DISABLED_TitleStartingWithTwoIgnoredWordsKeepsItsIdAcrossRestarts) {
	// "The A Team" is saved as "A Team,The", which loads back as "Team,The,A": the song no longer matches and gets a new id
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("Ed Sheeran", "The A Team")}, 3, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, DISABLED_ArtistStartingWithTwoIgnoredWordsKeepsItsIdAcrossRestarts) {
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("La La Land (Emma Stone)", "Audition")}, 3, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, DISABLED_OtherSongsKeepTheirIdsAcrossRestarts) {
	// A song that is added again with a new id must not take the id of another song
	SongItems items;
	auto const theATeam = makeSong("Ed Sheeran", "The A Team");
	auto const yesterday = makeSong("The Beatles", "Yesterday");
	idsOverRestarts({theATeam, yesterday}, 3, items);
	EXPECT_EQ(items.lookup(*theATeam), std::optional<SongId>(0));
	EXPECT_EQ(items.lookup(*yesterday), std::optional<SongId>(1));
	EXPECT_EQ(items.size(), 2u);
}
