#pragma once

#include "color.hh"
#include "graphic/glmath.hh"

#include <array>
#include <cstddef>
#include <limits>
#include <random>
#include <vector>

/// One piece of confetti, star or sparkle in the air.
/// Lengths are in one unit for x and y (e.g. the screen width), with y pointing down. Times are in seconds.
struct Particle {
	enum class Kind {
		CONFETTI, ///< Paper that tumbles and sways as it falls slowly
		STAR, ///< Heavy, so it flies a parabola. It spins in the plane of the screen and leaves a trail of sparkles.
		SPARKLE ///< Pulses and fades out in the air
	};

	Kind kind = Kind::CONFETTI;
	glmath::vec2 position = glmath::vec2(0.0f);
	glmath::vec2 velocity = glmath::vec2(0.0f);
	Color color;
	float size = 0.01f; ///< Length of its longest side
	float gravity = 0.0f; ///< Stars only: the air does not slow them down
	float drag = 1.0f; ///< How fast the air takes it to its falling speed (1/s)
	float fallSpeed = 0.1f; ///< Average falling speed once the air has stopped it
	float angle = 0.0f; ///< Rotation in the plane of the screen
	float spin = 0.0f; ///< Speed of angle
	float tumble = 0.0f; ///< Rotation about its own long axis: flat towards the viewer at 0, edge-on at pi/2
	float tumbleSpeed = 0.0f;
	float sway = 0.0f; ///< Phase of the swaying from side to side, or of the pulsing of a sparkle
	float swayRate = 0.0f; ///< Speed of sway
	float swaySpeed = 0.0f; ///< Fastest sideways speed that the swaying aims for
	float age = 0.0f;
	float lifetime = std::numeric_limits<float>::infinity(); ///< A star that gets this old explodes
	float nextSparkle = 0.0f; ///< Stars only: seconds until the next sparkle of the trail

	/// 1 when flat towards the viewer, 0 when edge-on
	float flatness() const;
	/// What to multiply the color with: paper darkens as it turns away, and glints (above 1) when flat
	float brightness() const;
	/// 0 (invisible) to 1
	float opacity() const;
	/// Corners as it is seen now, in triangle strip order: top left, top right, bottom left, bottom right
	std::array<glmath::vec2, 4> corners() const;
};

/// Moves particles through the air. It only calculates: drawing them is up to the caller.
class ParticleSystem {
  public:
	/// Particles are not added past this many, to keep slow computers going
	static constexpr std::size_t CAPACITY = 6000;

	/// Where confetti comes from
	struct Cannon {
		glmath::vec2 position = glmath::vec2(0.0f);
		glmath::vec2 velocity = glmath::vec2(0.0f, -1.0f); ///< Of the fastest particles, in the middle of the spread
		float spread = 0.3f; ///< Largest angle away from the direction of velocity, in radians
		std::vector<Color> colors; ///< Each particle gets one of these; white if there are none
	};

	explicit ParticleSystem(std::mt19937::result_type seed = std::random_device()()): m_random(seed) {}

	/// Shoot this many pieces of confetti, all at once
	void fire(Cannon const& cannon, std::size_t count);
	/// Launch this many stars, all at once. Each flies its own parabola: most stay on the screen, and some go far above it
	/// and come back down on the other side. A few are duds, that explode on their way.
	/// @param reach the width (negative to go left) and the height of the screen
	void launchStars(glmath::vec2 const& position, glmath::vec2 const& reach, Color const& color, std::size_t count);
	/// Move on in time, and remove the particles that burned out or left the screen for good.
	/// A long time (e.g. while a screen loads) counts as a short one, so that nothing jumps.
	/// @param bottom of the screen. Its center is at 0, 0, so its top is at -bottom.
	/// @return how many stars exploded
	unsigned update(float seconds, float bottom);
	void clear() { m_particles.clear(); }

	bool empty() const { return m_particles.empty(); }
	std::size_t size() const { return m_particles.size(); }
	std::vector<Particle> const& particles() const { return m_particles; }

  private:
	float random(float min, float max);
	/// A bell curve (normal distribution) without its far ends, which would be too small or too big
	float bell(float mean, float deviation);
	void addSparkle(Particle const& p);
	void leaveTrail(Particle& star, float seconds, float top);
	void explode(Particle const& star);

	std::mt19937 m_random;
	std::vector<Particle> m_particles;
	std::vector<Particle> m_new; ///< Sparkles made during an update, and kept to reuse its memory
};
