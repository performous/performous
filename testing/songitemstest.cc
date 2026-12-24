#include "common.hh"

#include "game/configuration.hh"
#include "game/song.hh"
#include "game/songitems.hh"
#include "game/unicode.hh"
#include "game/xml.hh"

#include <nlohmann/json.hpp>

#include <atomic>
#include <initializer_list>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {
	/// SongItems collates artist and title with game/sorting_ignore from the global config, so each test sets its own
	struct UnitTest_SongItems: public testing::Test {
		void SetUp() override {
			config.swap(m_savedConfig);
			setSortingIgnore({"The", "A", "La"});
		}
		void TearDown() override {
			config.swap(m_savedConfig);
		}

		static void setSortingIgnore(ConfigItem::StringList const& words) {
			ConfigItem ignored(words);
			ignored.setType("string_list");
			config["game/sorting_ignore"] = ignored;
		}

		/// Loads the song elements of a database file
		static SongItems load(std::string const& elements) {
			tinyxml2::XMLDocument doc;
			std::string const content = "<songs>" + elements + "</songs>";
			if (xml::parseMemory(doc, content) != tinyxml2::XML_SUCCESS)
				throw std::runtime_error(xml::errorStr(doc));
			auto const root = xml::rootElement(doc);
			if (!root) throw std::runtime_error("Missing root element");
			SongItems items;
			items.load(xml::childElements(root->get(), "song"));
			return items;
		}

		/// A song as the song scan builds it from the cache
		static std::shared_ptr<Song> makeSong(std::string const& artist, std::string const& title) {
			return std::make_shared<Song>(nlohmann::json{{"artist", artist}, {"title", title}});
		}

		/// Saves the items and loads them into a fresh list, as closing and starting the game does
		static SongItems restart(SongItems& items) {
			tinyxml2::XMLDocument doc;
			auto& root = xml::createRootElement(doc, "songs");
			items.save(root);
			SongItems reloaded;
			reloaded.load(xml::childElements(root, "song"));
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

TEST_F(UnitTest_SongItems, GetSongIdOfNoSongThrows) {
	SongItems items;
	items.addSongItem("Queen", "Bohemian Rhapsody");  // An item from the database whose song is not found yet
	EXPECT_THROW(items.getSongId(nullptr), std::logic_error);
}

TEST_F(UnitTest_SongItems, AddingNoSongThrowsAndAddsNothing) {
	SongItems items;
	EXPECT_THROW(items.addSong(nullptr), std::logic_error);
	EXPECT_EQ(items.size(), 0u);
}

// addSongItem

TEST_F(UnitTest_SongItems, AddSongItemGivesATakenIdANewOne) {
	SongItems items;
	EXPECT_EQ(items.addSongItem("Queen", "Bohemian Rhapsody", false, 5), 5u);
	EXPECT_EQ(items.addSongItem("Queen", "Radio Ga Ga", false, 5), 6u);
	EXPECT_EQ(items.size(), 2u);
}

TEST_F(UnitTest_SongItems, AddSongItemStoresTheNameAsGiven) {
	SongItems items;
	auto const id = items.addSongItem("The Beatles", "Yesterday");
	EXPECT_EQ(items.lookup(id), std::optional<std::string>("The Beatles - Yesterday"));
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
	tinyxml2::XMLDocument doc;
	ASSERT_EQ(xml::parseMemory(doc, R"(<songs><song artist="Queen" title="Radio Ga Ga"/></songs>)"), tinyxml2::XML_SUCCESS);
	auto const root = xml::rootElement(doc);
	ASSERT_TRUE(root.has_value());
	SongItems items;
	EXPECT_THROW(items.load(xml::childElements(root->get(), "song")), SongItemsException);
}

TEST_F(UnitTest_SongItems, LoadKeepsTheSavedSortingForm) {
	// load() used to sort the saved "A Team,The" a second time, into "Team,The,A" (#992)
	tinyxml2::XMLDocument doc;
	ASSERT_EQ(xml::parseMemory(doc, R"(<songs><song id="4" artist="Ed Sheeran" title="A Team,The"/></songs>)"), tinyxml2::XML_SUCCESS);
	auto const root = xml::rootElement(doc);
	ASSERT_TRUE(root.has_value());
	SongItems items;
	items.load(xml::childElements(root->get(), "song"));
	EXPECT_EQ(items.lookup(SongId{4}), std::optional<std::string>("Ed Sheeran - A Team,The"));
	EXPECT_EQ(items.lookup(*makeSong("Ed Sheeran", "The A Team")), std::optional<SongId>(4));
}

// Restarts: a song must keep the id its hiscores are saved under (#992)
// Each start used to sort the saved sorting form a second time, so a title or artist that starts with two words
// of game/sorting_ignore no longer matched its song and got a new id.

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

TEST_F(UnitTest_SongItems, TitleStartingWithTwoIgnoredWordsKeepsItsIdAcrossRestarts) {
	// "The A Team" is saved as "A Team,The", which loads back as "Team,The,A": the song no longer matches and gets a new id
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("Ed Sheeran", "The A Team")}, 3, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, ArtistStartingWithTwoIgnoredWordsKeepsItsIdAcrossRestarts) {
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("La La Land (Emma Stone)", "Audition")}, 3, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, OtherSongsKeepTheirIdsAcrossRestarts) {
	// A song that is added again with a new id must not take the id of another song
	SongItems items;
	auto const theATeam = makeSong("Ed Sheeran", "The A Team");
	auto const yesterday = makeSong("The Beatles", "Yesterday");
	idsOverRestarts({theATeam, yesterday}, 3, items);
	EXPECT_EQ(items.lookup(*theATeam), std::optional<SongId>(0));
	EXPECT_EQ(items.lookup(*yesterday), std::optional<SongId>(1));
	EXPECT_EQ(items.size(), 2u);
}

// UnicodeUtil::collate, which makes the sorting forms

namespace {
	std::string collated(std::string const& text) {
		songMetadata m{{"text", text}};
		UnicodeUtil::collate(m);
		return m["text"];
	}
}

TEST_F(UnitTest_SongItems, CollateMovesALeadingIgnoredWordToTheEnd) {
	EXPECT_EQ("Beatles,The", collated("The Beatles"));
	EXPECT_EQ("Beatles,the", collated("the Beatles"));  // Matched without case, kept as written
	EXPECT_EQ("Theatre", collated("Theatre"));
	EXPECT_EQ("Beatles", collated("Beatles"));
}

TEST_F(UnitTest_SongItems, CollateWithNoIgnoredWordsKeepsTheText) {
	// Used to build an invalid pattern and throw, so that no song could be loaded
	setSortingIgnore({});
	EXPECT_EQ("The Beatles", collated("The Beatles"));
}

TEST_F(UnitTest_SongItems, CollateTakesIgnoredWordsLiterally) {
	setSortingIgnore({"A.", "(The"});
	EXPECT_EQ("AX Band", collated("AX Band"));  // '.' is not "any character"
	EXPECT_EQ("Band,A.", collated("A. Band"));
	EXPECT_EQ("Band,(The", collated("(The Band"));
}

TEST_F(UnitTest_SongItems, CollateIgnoresDuplicateAndEmptyWords) {
	setSortingIgnore({"The", "", "A", "The"});
	EXPECT_EQ("Beatles,The", collated("The Beatles"));
	EXPECT_EQ("Team,A", collated("A Team"));
	EXPECT_EQ(" Space", collated(" Space"));
}

TEST_F(UnitTest_SongItems, CollateFollowsAChangedList) {
	EXPECT_EQ("Beatles,The", collated("The Beatles"));
	setSortingIgnore({"Les"});
	EXPECT_EQ("The Beatles", collated("The Beatles"));
	EXPECT_EQ("Miserables,Les", collated("Les Miserables"));
}

// Original artist and title: the database keeps the name the song file gives. It used to keep the sorting form of
// game/sorting_ignore ("Beatles,The"), which changes with that setting and so cannot identify a song.

TEST_F(UnitTest_SongItems, ChangingSortingIgnoreKeepsTheIds) {
	SongItems items;
	items.addSong(makeSong("The Beatles", "Yesterday"));
	items.addSong(makeSong("Ed Sheeran", "The A Team"));
	items = restart(items);
	setSortingIgnore({"A"});
	items.addSong(makeSong("The Beatles", "Yesterday"));
	items.addSong(makeSong("Ed Sheeran", "The A Team"));
	EXPECT_EQ(items.lookup(*makeSong("The Beatles", "Yesterday")), std::optional<SongId>(0));
	EXPECT_EQ(items.lookup(*makeSong("Ed Sheeran", "The A Team")), std::optional<SongId>(1));
	EXPECT_EQ(items.size(), 2u);
}

TEST_F(UnitTest_SongItems, SaveWritesTheOriginalArtistAndTitle) {
	// Performous 1.3.1 sorts artist and title when it loads them, so the original name is also what it expects
	SongItems items;
	items.addSong(makeSong("The Beatles", "Yesterday"));
	tinyxml2::XMLDocument doc;
	auto& root = xml::createRootElement(doc, "songs");
	items.save(root);
	auto const songs = xml::childElements(root, "song");
	ASSERT_EQ(songs.size(), 1u);
	auto const& element = songs.front().get();
	EXPECT_EQ(xml::findAttribute(element, "artist"), std::optional<std::string>("The Beatles"));
	EXPECT_EQ(xml::findAttribute(element, "title"), std::optional<std::string>("Yesterday"));
}

TEST_F(UnitTest_SongItems, OldDatabaseStillFindsItsSongs) {
	// A database saved by an older version holds the sorting form
	auto items = load(R"(<song id="7" artist="Beatles,The" title="Yesterday"/>)");
	items.addSong(makeSong("The Beatles", "Yesterday"));
	EXPECT_EQ(items.lookup(*makeSong("The Beatles", "Yesterday")), std::optional<SongId>(7));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, OldDatabaseIsSavedWithTheOriginalName) {
	auto items = load(R"(<song id="7" artist="Beatles,The" title="Yesterday"/>)");
	items.addSong(makeSong("The Beatles", "Yesterday"));
	EXPECT_EQ(items.lookup(SongId{7}), std::optional<std::string>("The Beatles - Yesterday"));
	// From now on the song no longer depends on game/sorting_ignore
	items = restart(items);
	setSortingIgnore({"A"});
	items.addSong(makeSong("The Beatles", "Yesterday"));
	EXPECT_EQ(items.lookup(*makeSong("The Beatles", "Yesterday")), std::optional<SongId>(7));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, AnItemWithTheOriginalNameIsPreferredToAnOldOne) {
	auto items = load(R"(<song id="3" artist="Beatles,The" title="Yesterday"/><song id="9" artist="The Beatles" title="Yesterday"/>)");
	EXPECT_EQ(items.lookup(*makeSong("The Beatles", "Yesterday")), std::optional<SongId>(9));
}

// Merging the duplicates that #992 left in databases saved by older versions

TEST_F(UnitTest_SongItems, MergeDuplicatesJoinsTheItemsOfOneSong) {
	// Three starts of an older version: ids 0 and 1 were sorted again, id 2 is the one the song is found by
	auto items = load(R"(<song id="0" artist="Ed Sheeran" title="Team,The,A"/>)"
		R"(<song id="1" artist="Ed Sheeran" title="Team,The,A"/>)"
		R"(<song id="2" artist="Ed Sheeran" title="A Team,The"/>)"
		R"(<song id="3" artist="Queen" title="Bohemian Rhapsody"/>)");
	auto const merged = items.mergeDuplicates();
	EXPECT_THAT(merged, UnorderedElementsAre(std::pair<SongId const, SongId>(0, 2), std::pair<SongId const, SongId>(1, 2)));
	EXPECT_EQ(items.size(), 2u);
	EXPECT_EQ(items.lookup(*makeSong("Ed Sheeran", "The A Team")), std::optional<SongId>(2));
	EXPECT_EQ(items.lookup(*makeSong("Queen", "Bohemian Rhapsody")), std::optional<SongId>(3));
}

TEST_F(UnitTest_SongItems, MergeDuplicatesKeepsTheItemWithTheOriginalName) {
	// A start of this version already saved the original name on the item it found, the older ones were sorted again
	auto items = load(R"x(<song id="0" artist="Land (Emma Stone),La,La" title="Audition"/>)x"
		R"x(<song id="4" artist="La La Land (Emma Stone)" title="Audition"/>)x"
		R"x(<song id="5" artist="Land (Emma Stone),La,La" title="Audition"/>)x");
	auto const merged = items.mergeDuplicates();
	EXPECT_THAT(merged, UnorderedElementsAre(std::pair<SongId const, SongId>(0, 4), std::pair<SongId const, SongId>(5, 4)));
	EXPECT_EQ(items.lookup(*makeSong("La La Land (Emma Stone)", "Audition")), std::optional<SongId>(4));
}

TEST_F(UnitTest_SongItems, MergeDuplicatesKeepsDifferentSongsApart) {
	auto items = load(R"(<song id="0" artist="The Beatles" title="Yesterday"/>)"
		R"(<song id="1" artist="The Beatles" title="Let It Be"/>)"
		R"(<song id="2" artist="Beatles" title="Yesterday"/>)"
		R"(<song id="3" artist="Ed Sheeran" title="The A Team"/>)");
	EXPECT_THAT(items.mergeDuplicates(), IsEmpty());
	EXPECT_EQ(items.size(), 4u);
}

TEST_F(UnitTest_SongItems, MergeDuplicatesKeepsTheLowestIdOfTwoEqualNames) {
	// lookup() ignores case and finds the lowest id, so the other one never got hiscores of its own
	auto items = load(R"(<song id="2" artist="Queen" title="Bohemian Rhapsody"/><song id="6" artist="QUEEN" title="bohemian rhapsody"/>)");
	EXPECT_THAT(items.mergeDuplicates(), UnorderedElementsAre(std::pair<SongId const, SongId>(6, 2)));
}

TEST_F(UnitTest_SongItems, MergeDuplicatesOfAStableDatabaseDoesNothing) {
	SongItems items;
	items.addSong(makeSong("Ed Sheeran", "The A Team"));
	items.addSong(makeSong("The Beatles", "Yesterday"));
	items = restart(items);
	EXPECT_THAT(items.mergeDuplicates(), IsEmpty());
	EXPECT_EQ(items.size(), 2u);
}

// A name can start with the same ignored word three times or more ("La La La Love Song"): each start of an older
// version moved one more word to the end, so several of the old items still change when sorted.

TEST_F(UnitTest_SongItems, TitleStartingWithThreeIgnoredWordsKeepsItsIdAcrossRestarts) {
	SongItems items;
	auto const ids = idsOverRestarts({makeSong("Toshinobu Kubota", "La La La Love Song")}, 4, items);
	EXPECT_THAT(ids, ElementsAre(0u, 0u, 0u, 0u, 0u));
	EXPECT_EQ(items.size(), 1u);
}

TEST_F(UnitTest_SongItems, MergeDuplicatesOfThreeIgnoredWordsKeepsTheItemTheSongIsFoundBy) {
	// Four starts of an older version: id 2 holds the sorting form the song is found by, ids 0 and 1 were sorted again
	// and are never found, even though id 1 still changes when sorted
	auto items = load(R"(<song id="0" artist="Toshinobu Kubota" title="Love Song,La,La,La"/>)"
		R"(<song id="1" artist="Toshinobu Kubota" title="La Love Song,La,La"/>)"
		R"(<song id="2" artist="Toshinobu Kubota" title="La La Love Song,La"/>)");
	auto const merged = items.mergeDuplicates();
	EXPECT_THAT(merged, UnorderedElementsAre(std::pair<SongId const, SongId>(0, 2), std::pair<SongId const, SongId>(1, 2)));
	EXPECT_EQ(items.size(), 1u);
	EXPECT_EQ(items.lookup(*makeSong("Toshinobu Kubota", "La La La Love Song")), std::optional<SongId>(2));
}

TEST_F(UnitTest_SongItems, MergeDuplicatesOfFiveIgnoredWordsKeepsTheItemTheSongIsFoundBy) {
	// The artist was sorted at each start too, but "Blendells,The" no longer changes
	auto items = load(R"(<song id="0" artist="Blendells,The" title="La La,La,La,La"/>)"
		R"(<song id="1" artist="Blendells,The" title="La La La,La,La"/>)"
		R"(<song id="2" artist="Blendells,The" title="La La La La,La"/>)");
	auto const merged = items.mergeDuplicates();
	EXPECT_THAT(merged, UnorderedElementsAre(std::pair<SongId const, SongId>(0, 2), std::pair<SongId const, SongId>(1, 2)));
	EXPECT_EQ(items.lookup(*makeSong("The Blendells", "La La La La La")), std::optional<SongId>(2));
}

TEST_F(UnitTest_SongItems, MergeDuplicatesOfThreeIgnoredWordsPrefersTheOriginalName) {
	auto items = load(R"(<song id="1" artist="Toshinobu Kubota" title="La Love Song,La,La"/>)"
		R"(<song id="2" artist="Toshinobu Kubota" title="La La Love Song,La"/>)"
		R"(<song id="3" artist="Toshinobu Kubota" title="La La La Love Song"/>)");
	auto const merged = items.mergeDuplicates();
	EXPECT_THAT(merged, UnorderedElementsAre(std::pair<SongId const, SongId>(1, 3), std::pair<SongId const, SongId>(2, 3)));
	EXPECT_EQ(items.lookup(*makeSong("Toshinobu Kubota", "La La La Love Song")), std::optional<SongId>(3));
}

// Thread safety: the song loader thread adds songs while the main thread looks them up (e.g. to sort by score)

TEST_F(UnitTest_SongItems, AddingAndLookingUpFromTwoThreadsIsSafe) {
	SongItems items;
	std::vector<std::shared_ptr<Song>> songs;
	for (int i = 0; i < 400; ++i) songs.push_back(makeSong("Artist " + std::to_string(i), "Title " + std::to_string(i)));
	std::atomic<bool> done{false};
	std::thread loader([&] {
		for (auto const& song: songs) items.addSong(song);
		done = true;
	});
	std::size_t found = 0;
	while (!done) {
		for (auto const& song: songs) found += items.lookup(*song).has_value();
	}
	loader.join();
	EXPECT_EQ(songs.size(), items.size());
	for (auto const& song: songs) EXPECT_TRUE(items.lookup(*song).has_value());
	(void)found;
}

// The indexes behind lookup() and getSongId()

TEST_F(UnitTest_SongItems, LookupFoldsCaseThatChangesLetters) {
	SongItems items;
	items.addSong(makeSong("Die Ärzte", "Straße"));
	EXPECT_TRUE(items.lookup(*makeSong("DIE ÄRZTE", "STRASSE")).has_value());
}

TEST_F(UnitTest_SongItems, CopiesFindTheSameSongs) {
	SongItems items;
	auto const song = makeSong("Queen", "Bohemian Rhapsody");
	items.addSong(song);
	SongItems const copied(items);
	SongItems assigned;
	assigned.addSong(makeSong("Queen", "Radio Ga Ga"));
	assigned = items;
	for (SongItems const* copy: std::initializer_list<SongItems const*>{&copied, &assigned}) {
		EXPECT_EQ(copy->lookup(*song), items.lookup(*song));
		EXPECT_EQ(copy->getSongId(song), items.getSongId(song));
		EXPECT_EQ(copy->getSong(items.getSongId(song)), song);
		EXPECT_FALSE(copy->lookup(*makeSong("Queen", "Radio Ga Ga")).has_value());
	}
}

TEST_F(UnitTest_SongItems, ASongAddedAgainIsFoundByItsNewSong) {
	SongItems items;
	items.addSong(makeSong("Queen", "Bohemian Rhapsody"));
	auto const again = makeSong("Queen", "Bohemian Rhapsody");  // The next scan makes a new Song for the same file
	items.addSong(again);
	auto const id = items.getSongId(again);
	EXPECT_EQ(items.getSong(id), again);
	EXPECT_EQ(items.lookup(*again), std::optional<SongId>(id));
}

TEST_F(UnitTest_SongItems, NewIdsFollowTheHighestId) {
	SongItems items;
	items.addSongItem("Queen", "Bohemian Rhapsody", false, 40);
	items.addSongItem("Queen", "Radio Ga Ga", false, 7);
	auto const song = makeSong("Queen", "Killer Queen");
	items.addSong(song);
	EXPECT_EQ(items.getSongId(song), 41u);
}
