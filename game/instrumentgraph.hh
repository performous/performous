#pragma once

#include <vector>

#include "game.hh"
#include "audio.hh"
#include "animvalue.hh"
#include "notes.hh"
#include "playevent.hh"
#include "controllers.hh"
#include "graphic/texture.hh"
#include "graphic/opengl_text.hh"
#include "graphic/glutil.hh"
#include "menu.hh"
#include "screen.hh"
#include "fs.hh"
#include "util.hh"
#include "graphic/color_trans.hh"
#include "graphic/transform.hh"

#include <nlohmann/json_fwd.hpp>

#include <cstdint>

/// Represents popup messages
class Popup {
  public:
	/// Constructor
	Popup(std::string msg, Color c, double speed, SvgTxtThemeSimple* popupText, std::string info = "", SvgTxtTheme* infoText = nullptr):
	  m_msg(msg), m_color(c), m_anim(AnimValue(0.0, speed)), m_popupText(popupText), m_info(info), m_infoText(infoText)
	{
		m_anim.setTarget(1.0, false);
	}
	/// Draw the popup
	/// Returns false if it is expired
	bool draw(Window& window) {
		double anim = m_anim.get();
		if (anim <= 0.0 || !m_popupText) return false;
		float a = static_cast<float>(1.0 - anim);
		m_color.a = a;
		ColorTrans color(window, m_color);
		m_popupText->render(m_msg);
		{
			using namespace glmath;
			Transform trans(window, translate(vec3(0.0f, 0.0f, 0.5f * anim)));
			m_popupText->dimensions().center(static_cast<float>(0.1f - 0.03f * anim)).middle().stretch(0.2f, 0.2f);
			m_popupText->draw(window);
		}
		if (m_info != "" && m_infoText) {
			m_infoText->dimensions.screenBottom(-0.02f).middle(-0.12f);
			m_infoText->draw(window, m_info);
		}
		if (anim > 0.999) m_anim.setTarget(0.0, true);
		return true;
	}
  private:
	std::string m_msg;  /// Popup text
	Color m_color;  /// Color
	AnimValue m_anim;  /// Animation timer
	SvgTxtThemeSimple* m_popupText;  /// Font for popup
	std::string m_info;  /// Text to show in the bottom
	SvgTxtTheme* m_infoText;  /// Font for the additional text
};


class Audio;
class Game;
class Song;
class ThemeInstrumentMenu;

class InstrumentGraph {
public:
	/// Constructor
	InstrumentGraph(Game &game, Audio& audio, Song const& song, input::DevicePtr dev);
	/// Virtual destructor
	virtual ~InstrumentGraph();

	// Interface functions
	virtual void draw(double time) = 0;
	virtual void engine() = 0;
	virtual void process(input::Event const&) {}
	virtual std::string getTrack() const = 0;
	virtual std::string getDifficultyString() const = 0;
	virtual std::string getModeId() const = 0;
	virtual void changeTrack(int dir = 1) = 0;
	virtual void changeDifficulty(int dir = 1) = 0;

	// General shared functions
	bool dead() const;
	void setupPauseMenu();
	virtual bool canSaveReport() const { return false; } ///< Can this player's game be saved for a bug report?
	virtual void saveReport() {}
	void doUpdates();
	void drawMenu();
	void toggleMenu(int forcestate = -1); // 0 = close, 1 = open, -1 = auto/toggle
	void togglePause(int);
	void quit(int);
	void unjoin();

	// General getters
	bool joining(double time) const { return time < m_jointime; }
	bool ready() const { return m_ready; };
	bool menuOpen() const { return m_menu.isOpen(); }
	void position(float cx, float width, bool singlePlayer = true) {
		m_cx.setTarget(cx);
		m_width.setTarget(width);
		m_multiplayerBlend.setTarget(singlePlayer ? 0.0 : 1.0);
	}
	size_t stream() const { return m_stream; }
	virtual double correctness() const { return m_correctness.get(); }
	virtual unsigned getScore() const { return static_cast<unsigned>(clamp(m_score * m_scoreFactor, 0.0, 10000.0)); }
	input::DevType getGraphType() const { return m_dev->type; }
	virtual double getWhammy() const { return 0; }
	bool isKeyboard() const { return m_dev->source.isKeyboard(); }
	/// identifies the physical controller (unique among connected devices for this session)
	std::string getSourceId() const { return m_dev->source.toString(); }

  protected:
	// Core stuff
	Game& m_game;
	Audio& m_audio;
	Song const& m_song;
	size_t m_stream; /// audio stream number
	input::DevicePtr m_dev;
	AnimValue m_cx, m_width; /// controls horizontal position and width smoothly
	AnimValue m_multiplayerBlend; /// smoothly blends 0 (single player) to 1 (multiplayer)
	using Event = PlayEvent;
	typedef std::vector<Event> Events;
	Events m_events;
	typedef std::vector<Popup> Popups;
	Popups m_popups;
	Menu m_menu;

	// Shared functions for derived classes
	void drawPopups();
	void handleCountdown(double time, double beginTime);
	/// A game report (see GameRecorder) with what does not depend on the instrument, for the song in notesFile
	nlohmann::json reportBase(fs::path const& notesFile) const;
	/// The player's controller, as named in game reports
	std::string reportDevice() const;
	/// Save a game report and tell the player where
	void writeReport(nlohmann::json const& report);

	// Functions not really shared, but needed here
	Color const& color(unsigned fret) const;

	// Media
	Texture m_button;
	Texture m_arrow_up;
	Texture m_arrow_down;
	Texture m_arrow_left;
	Texture m_arrow_right;
	SvgTxtTheme m_text;
	std::unique_ptr<SvgTxtThemeSimple> m_popupText;
	std::unique_ptr<SvgTxtThemeSimple> m_scoreText;
	std::unique_ptr<SvgTxtThemeSimple> m_streakText;
	std::unique_ptr<ThemeInstrumentMenu> m_menuTheme;

	// Dynamic stuff for join menu
	ConfigItem m_selectedTrack; /// menu modifies this to select track
	ConfigItem m_selectedDifficulty; /// menu modifies this to select difficulty
	ConfigItem m_rejoin; /// menu sets this if we want to re-join
	ConfigItem m_leftymode; /// switch guitar notes to right-to-left direction
	std::string m_trackOpt;
	std::string m_difficultyOpt;
	std::string m_leftyOpt;

	// Misc counters etc.
	unsigned m_pads; /// how many panels the current gaming mode uses
	bool m_pressed[max_panels]; /// is certain panel pressed currently
	AnimValue m_pressed_anim[max_panels]; /// animation for panel pressing
	AnimValue m_correctness;
	double m_score; /// unnormalized scores
	double m_scoreFactor; /// normalization factor
	double m_starmeter; /// when this is high enough, GodMode becomes available
	int m_streak; /// player's current streak/combo
	int m_longestStreak; /// player's longest streak/combo
	int m_bigStreak; /// next limit when a popup appears
	int m_countdown; /// countdown counter
	double m_jointime; /// when the player joined
	unsigned m_dead; /// how many notes has been passed without hitting buttons
	bool m_ready;
};
