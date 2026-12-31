#pragma once

#include "color.hh"
#include "particles.hh"

#include <vector>

/// The show for new high scores: two cannons in the bottom corners of the screen shoot confetti and stars.
/// It decides what is shot and when. Confetti draws it and plays its sounds.
class Celebration {
  public:
	enum class Stars {
		SILVER, ///< For a place near the top of the list
		GOLD ///< For a new top score
	};

	/// What happened during an update, for the sounds
	struct Fired {
		unsigned shots = 0; ///< Cannons that went off
		bool stars = false; ///< Whether stars came out, with their crackling trails
		unsigned explosions = 0; ///< Stars that exploded
	};

	Celebration() = default;
	explicit Celebration(std::mt19937::result_type seed): m_particles(seed) {}

	/// Add a blast of confetti for one score. The scores added before it goes off share one blast: it is as big as
	/// the best of them deserves, in the colors of all their players.
	/// @param size from Hiscore::celebration(): 0 adds nothing, 1 the most
	/// @param color of the player
	void addConfetti(float size, Color const& color);
	/// Add a blast of stars, unless one of the same kind is still to go off. Silver goes before gold.
	void addStars(Stars stars);
	/// Move on in time.
	/// @param height of the screen, in screen widths (its center is at 0, 0)
	Fired update(float seconds, float height);
	void clear();

	/// Nothing in the air and nothing left to shoot
	bool empty() const { return m_blasts.empty() && m_particles.empty(); }
	ParticleSystem const& particles() const { return m_particles; }

  private:
	enum class Kind { CONFETTI, SILVER, GOLD };
	struct Blast {
		Kind kind;
		float delay; ///< Seconds until the left cannon is fired. The right one follows shortly after.
		std::size_t count; ///< From each cannon
		std::vector<Color> colors;
		bool leftFired = false;
	};

	Blast* findWaiting(Kind kind);
	void fire(Blast const& blast, bool left, float height);

	ParticleSystem m_particles;
	std::vector<Blast> m_blasts; ///< Still to be fired
};
