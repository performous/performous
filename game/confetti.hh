#pragma once

#include "animvalue.hh"
#include "celebration.hh"
#include "graphic/glutil.hh"

class Audio;
class Window;

/// Draws the Celebration of new high scores over any screen, and plays its sounds.
class Confetti {
  public:
	Confetti();
	/// Load the sounds
	static void loadSamples(Audio& audio);

	/// Celebrate a new high score, see Celebration::add()
	void celebrate(float size, Color const& color) { m_celebration.add(size, color); }
	/// Stop at once, and remove what is in the air
	void clear() { m_celebration.clear(); }
	/// Move on in time and draw. Call it once per frame, also when there is nothing to draw.
	void draw(Window& window, Audio& audio);

  private:
	void playSounds(Audio& audio, Celebration::Fired const& fired);

	Celebration m_celebration;
	Time m_time;
	unsigned m_nextPop = 0;
	glutil::VertexArray m_paper, m_stars, m_sparkles; ///< Only used while drawing, and kept to reuse their memory
};
