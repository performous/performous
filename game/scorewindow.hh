#pragma once

class Database;

#include "animvalue.hh"
#include "instruments.hh"
#include "progressbar.hh"
#include "texture.hh"
#include "theme.hh"

#include <memory>

class Song;

/// shows score at end of song
class ScoreWindow {
  public:
	ScoreWindow(Game&, Instruments& instruments, Database& database, std::shared_ptr<Song> const& song);

	/// draws ScoreWindow
	void draw();
	bool empty();

  private:
	Game& m_game;
	Database& m_database;
	AnimValue m_pos;
	Texture m_bg;
	ProgressBar m_scoreBar;
	SvgTxtThemeSimple m_score_text;
	SvgTxtTheme m_score_rank;
	std::string m_rank;
};

