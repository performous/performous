#pragma once

#include "animvalue.hh"
#include "controllers.hh"
#include "screen.hh"
#include "theme.hh"
#include "song.hh" // for MusicFiles class
#include "songs.hh"
#include "textinput.hh"
#include "video.hh"
#include "playlist.hh"
#include "previewbeats.hh"
#include "menu.hh"
#include "aubio/aubio.h"
#include <unordered_map>

class Audio;
class Database;
class Song;
class Texture;
class ThemeSongs;

class Backgrounds;
class ThemeInstrumentMenu;

/// song chooser screen
class ScreenSongs : public Screen {
public:
	/// constructor
	ScreenSongs(Game &game, std::string const& name, Audio& audio, Songs& songs, Database& database);
	void enter();
	void exit();
	void reloadGL();
	void menuBrowse(Songs::SortChange dir); ///< Left/Right on menu options
	void manageEvent(SDL_Event event);
	void manageEvent(input::NavEvent const& event);
	Songs& getSongs() const { return m_songs; }
	void prepare();
	void draw();
	void drawCovers(double beat); ///< draw the cover browser (beat = brightness of the current cover)
	void drawGrid(double beat); ///< draw a page of covers as a grid (beat = brightness of the current cover)
	void drawPlaylist(double beat); ///< draw the covers of the current playlist (beat = brightness while it is selected)
	Texture& getCover(Song const& song); ///< get appropriate cover image for the song (incl. no cover)
	void drawJukebox(); ///< draw the songbrowser in jukebox mode (fullscreen, full previews, ...)
	PreviewBeats& previewBeats() { return m_previewBeats; }  ///< Found by the audio thread
private:
	void manageSharedKey(input::NavEvent const& event); ///< same behaviour for jukebox and normal mode
	bool isGridView() const; ///< is the grid view selected in the configuration (instead of the classic one)?
	void gridMove(int rows); ///< move the selection by a number of rows, stopping at both ends of the list
	void gridMoveRow(int dir, bool wrap); ///< move the selection to the row above (-1) or below (1); at the end of the list, continue at the other end if wrap is set
	void gridNextOption(); ///< select the next option (sort order, type filter etc.), and after the last one return to the songs
	void toggleView(); ///< switch between the classic view and the grid view
	void animateGrid(); ///< move the scrolling and the highlight of the grid towards the current song
	void updateGridCovers(std::size_t first, std::size_t last); ///< preload the covers around the songs [first, last) of the grid, and free the covers that are far away
	void drawGridBackground(); ///< darken the left side of the screen, where drawGridPanel() writes
	void drawGridPanel(std::string const& hiscore, std::string const& help); ///< draw the texts of the grid view: song information at the left, help below the covers
	std::string getGridStatus() const; ///< position in the song list and active search, filter and sort order
	double getCoverBeat() const; ///< brightness of the selected item, pulsing to the beat of the music
	void drawInstruments(Dimensions dim) const;
	void drawMultimedia();
	void update();
	void drawMenu();
	bool addSong(); ///< Add current song to playlist. Returns true if the playlist was empty.
	void sing(); ///< Enter singing screen with current playlist.
	void createPlaylistMenu();
	Texture* loadTextureFromMap(fs::path path);
	std::string getHighScoreText() const;

	Audio& m_audio;
	Songs& m_songs;
	Database& m_database;
	std::unique_ptr<Texture> m_songbg, m_songbg_ground, m_songbg_default;
	std::unique_ptr<Video> m_video;
	std::unique_ptr<ThemeSongs> theme;
	Song::MusicFiles m_playing;
	PreviewBeats m_previewBeats;
	AnimValue m_clock;
	AnimValue m_idleTimer;
	TextInput m_search;
	std::unique_ptr<Texture> m_singCover;
	std::unique_ptr<Texture> m_instrumentCover;
	std::unique_ptr<Texture> m_bandCover;
	std::unique_ptr<Texture> m_danceCover;
	std::unique_ptr<Texture> m_instrumentList;
	std::unique_ptr<ThemeInstrumentMenu> m_menuTheme;
	std::unordered_map<fs::path, std::unique_ptr<Texture>, FsPathHash> m_covers;
	unsigned m_menuPos;
	int m_infoPos;
	bool m_jukebox;
	AnimValue m_gridScroll; ///< row of songs at the top of the grid (not an integer while scrolling)
	AnimValue m_gridZoom; ///< highlight of the current cover (0 = normal size, 1 = enlarged)
	std::size_t m_gridCurrent = 0; ///< position of the highlighted song
	std::size_t m_gridPrevious = 0; ///< position of the song that was highlighted before, whose cover is shrinking
	std::size_t m_gridSongs = 0; ///< number of songs when the grid was last drawn (0 = start without animation)
	Menu m_menu;
};
