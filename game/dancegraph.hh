#pragma once

#include "danceengine.hh"
#include "gamerecorder.hh"
#include "instrumentgraph.hh"

class Song;

/// handles drawing of notes
class DanceGraph: public InstrumentGraph, private DanceEngine::Listener {
  public:
	/// constructor
	DanceGraph(Game &game, Audio& audio, Song const& song, input::DevicePtr dev);
	/** draws DanceGraph
	 * @param time at which time to draw
	 */
	void draw(double time) override;
	void engine() override;
	std::string getTrack() const override;
	std::string getDifficultyString() const override;
	std::string getModeId() const override;
	void changeTrack(int dir = 1) override;
	void changeDifficulty(int dir = 1) override;
	unsigned getScore() const override { return static_cast<unsigned>(clamp(m_engine.score() * m_engine.scoreFactor(), 0.0, 10000.0)); }
	bool canSaveReport() const override { return true; }
	void saveReport() override;

  private:
	// Difficulty & mode selection
	void setupJoinMenu();
	void updateJoinMenu();
	void setTrack(const std::string& track);
	void finalizeTrackChange();
	bool difficulty(DanceDifficulty level, bool check_only = false);
	DanceDifficulty m_level;
	std::string m_gamingMode; /// current game mode
	DanceTracks::const_iterator m_curTrackIt; /// iterator to the currently selected game mode

	// Drawing
	struct TrackLayout {
		XScreenPos slotWidth;
		XScreenPos trackWidth;
		XScreenPos trackCenterX;
		XScreenPos scoreCenterX;
		XScreenPos scoreMaxWidth;
	};
	void drawBeats(double time);
	void drawNote(DanceNote& note, double time);
	void drawInfo(double time, TrackLayout const& layout);
	void drawArrow(float arrow_i, Texture& tex, float ty1 = 0.0f, float ty2 = 1.0f);

	// Helpers
	float panel2x(float f) const { return getScale() * (-(static_cast<float>(m_pads) * 0.5f) + m_arrow_map[static_cast<unsigned>(f)] + 0.5f); } /// Get x for an arrow line
	float getScale() const { return 1.0f / static_cast<float>(m_pads) * 8.0f; }
	glutil::danceNoteUniforms m_uniforms;

	// DanceEngine::Listener
	void onStop() override;
	void onBigStreak(int streak) override;
	void onNotePassed(double time) override;

	DanceEngine m_engine; /// gameplay rules and scoring

	// Textures
	Texture m_beat;
	Texture m_arrows;
	Texture m_arrows_cursor;
	Texture m_arrows_hold;
	Texture m_mine;

	// Misc
	float m_arrow_map[max_panels]; /// game mode dependant mapping of arrows' ordering at cursor
	GameRecorder m_recorder; /// what happened, for bug reports
};
