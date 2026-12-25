#pragma once

#include "color.hh"
#include "particles.hh"

#include <vector>

/// The show for new high scores: two cannons in the bottom corners of the screen shoot confetti, stars and sparkles.
/// It decides what is shot and when. Confetti draws it and plays its sounds.
class Celebration {
  public:
	/// What was shot during an update, for the sounds
	struct Fired {
		unsigned shots = 0; ///< Cannons that went off
		bool shimmer = false; ///< Whether a new cloud of stars and sparkles came out
	};

	Celebration() = default;
	explicit Celebration(std::mt19937::result_type seed): m_particles(seed) {}

	/// Add the shots for one score, shortly after those already added this frame.
	/// @param size from Hiscore::celebration(): 0 adds nothing, 1 the most
	/// @param color of the player
	void add(float size, Color const& color);
	/// Move on in time.
	/// @param height of the screen, in screen widths (its center is at 0, 0)
	Fired update(float seconds, float height);
	void clear();

	/// Nothing in the air and nothing left to shoot
	bool empty() const { return m_shots.empty() && m_particles.empty(); }
	ParticleSystem const& particles() const { return m_particles; }

  private:
	struct Shot {
		float delay; ///< Seconds until it is fired
		bool left; ///< From the left corner of the screen, or else the right one
		bool shimmer;
		std::size_t confetti, stars, sparkles;
		std::vector<Color> colors, starColors, sparkleColors;
	};

	ParticleSystem m_particles;
	std::vector<Shot> m_shots; ///< Still to be fired
	float m_nextDelay = 0.0f; ///< So that players take turns instead of shooting all at once
};
