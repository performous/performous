#include "celebration.hh"

#include <algorithm>
#include <cmath>

namespace {
	constexpr float firstShot = 0.4f; ///< Once the score window has slid in
	constexpr float playerDelay = 0.2f;
	constexpr float volleyInterval = 0.45f;
	constexpr float secondCannonDelay = 0.09f; ///< Between the left and the right cannon
	constexpr float maxUpdate = 0.1f; ///< As in ParticleSystem: a pause, e.g. to load a screen, does not skip any of the show
	constexpr float usualHeight = 0.5625f; ///< Of a 16:9 screen

	Color blend(Color const& a, Color const& b, float amount) {
		return Color(std::lerp(a.r, b.r, amount), std::lerp(a.g, b.g, amount), std::lerp(a.b, b.b, amount));
	}

	std::size_t count(float most, float size) { return static_cast<std::size_t>(std::lround(most * size)); }
}

void Celebration::add(float size, Color const& color) {
	if (!(size > 0.0f)) return;
	size = std::min(size, 1.0f);
	Color const white, gold(1.0f, 0.6f, 0.05f);
	// Mostly the color of the player, with lighter paper for contrast (some players and instruments are dark)
	std::vector<Color> const colors{color, color, blend(color, white, 0.35f), blend(color, white, 0.7f), gold};

	// Gold and silver stand out from the paper, whatever the color of the player
	Color const silver(0.85f, 0.9f, 1.0f);
	std::vector<Color> const starColors{gold, gold, silver, blend(color, white, 0.35f)};
	std::vector<Color> const sparkleColors{white, blend(gold, white, 0.5f), blend(color, white, 0.5f)};

	// Both the number of shots and what is in each of them grow with the size: up to 8 volleys with 2400 pieces in all
	int const volleys = 1 + static_cast<int>(std::lround(7.0f * size));
	for (int volley = 0; volley < volleys; ++volley) {
		for (bool left: {true, false}) {
			Shot shot;
			shot.delay = firstShot + m_nextDelay + static_cast<float>(volley) * volleyInterval + (left ? 0.0f : secondCannonDelay);
			shot.left = left;
			shot.shimmer = left && volley % 4 == 0;
			shot.confetti = 25 + count(95.0f, size);
			shot.stars = 4 + count(7.0f, size);
			shot.sparkles = 8 + count(12.0f, size);
			shot.colors = colors;
			shot.starColors = starColors;
			shot.sparkleColors = sparkleColors;
			m_shots.push_back(std::move(shot));
		}
	}
	m_nextDelay += playerDelay;
}

Celebration::Fired Celebration::update(float seconds, float height) {
	Fired fired;
	if (!(seconds > 0.0f)) return fired;
	seconds = std::min(seconds, maxUpdate);
	m_nextDelay = 0.0f;
	m_particles.update(seconds, 0.5f * height);
	for (Shot& shot: m_shots) {
		shot.delay -= seconds;
		if (shot.delay > 0.0f) continue;
		float const inwards = shot.left ? 1.0f : -1.0f;
		ParticleSystem::Cannon cannon;
		cannon.position = glmath::vec2(-0.5f * inwards, 0.5f * height);
		// Far enough to meet the other cannon's confetti in the middle, and about as high as the screen
		cannon.velocity = glmath::vec2(1.2f * inwards, -1.7f * height / usualHeight);
		cannon.spread = 0.55f;
		// Paper last: with several players the air may be full, and then a few pieces less of it are not missed
		cannon.colors = shot.starColors;
		m_particles.fire(cannon, Particle::Kind::STAR, shot.stars);
		cannon.colors = shot.sparkleColors;
		m_particles.fire(cannon, Particle::Kind::SPARKLE, shot.sparkles);
		cannon.colors = shot.colors;
		m_particles.fire(cannon, Particle::Kind::CONFETTI, shot.confetti);
		++fired.shots;
		fired.shimmer = fired.shimmer || shot.shimmer;
	}
	std::erase_if(m_shots, [](Shot const& shot) { return shot.delay <= 0.0f; });
	return fired;
}

void Celebration::clear() {
	m_shots.clear();
	m_particles.clear();
	m_nextDelay = 0.0f;
}
