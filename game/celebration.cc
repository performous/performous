#include "celebration.hh"

#include <algorithm>
#include <cmath>

namespace {
	constexpr float confettiDelay = 0.4f; ///< Once the score window has slid in
	constexpr float starsDelay = 1.0f; ///< Shortly after the confetti, so that they are not lost in it
	constexpr float goldAfterSilver = 0.6f; ///< When there are both, gold is the finale
	constexpr float secondCannonDelay = 0.09f; ///< Between the left and the right cannon
	constexpr std::size_t starsPerCannon = 22;
	constexpr float maxUpdate = 0.1f; ///< As in ParticleSystem: a pause, e.g. to load a screen, does not skip any of the show
	constexpr float usualHeight = 0.5625f; ///< Of a 16:9 screen

	Color blend(Color const& a, Color const& b, float amount) {
		return Color(std::lerp(a.r, b.r, amount), std::lerp(a.g, b.g, amount), std::lerp(a.b, b.b, amount));
	}
}

Celebration::Blast* Celebration::findWaiting(Kind kind) {
	auto const it = std::find_if(m_blasts.begin(), m_blasts.end(), [kind](Blast const& b) { return b.kind == kind && !b.leftFired; });
	return it == m_blasts.end() ? nullptr : &*it;
}

void Celebration::addConfetti(float size, Color const& color) {
	if (!(size > 0.0f)) return;
	size = std::min(size, 1.0f);
	Blast* blast = findWaiting(Kind::CONFETTI);
	if (!blast) blast = &m_blasts.emplace_back(Blast{Kind::CONFETTI, confettiDelay, 0, {}});
	// Up to 960 pieces from each cannon. A small celebration has far fewer of them, or it would look as big as the others.
	blast->count = std::max(blast->count, static_cast<std::size_t>(std::lround((1.0f + 7.0f * size) * (25.0f + 95.0f * size))));
	// Mostly the color of the player, with lighter paper for contrast (some players and instruments are dark)
	Color const white, gold(1.0f, 0.6f, 0.05f);
	for (Color const& c: {color, color, blend(color, white, 0.35f), blend(color, white, 0.7f), gold}) blast->colors.push_back(c);
}

void Celebration::addStars(Stars stars) {
	bool const gold = stars == Stars::GOLD;
	Kind const kind = gold ? Kind::GOLD : Kind::SILVER;
	if (findWaiting(kind)) return;
	Color const color = gold ? Color(1.0f, 0.5f, 0.03f) : Color(0.5f, 0.57f, 0.7f);
	m_blasts.push_back(Blast{kind, starsDelay, starsPerCannon, {color}});
	Blast const* silver = findWaiting(Kind::SILVER);
	Blast* golden = findWaiting(Kind::GOLD);
	if (silver && golden) golden->delay = silver->delay + goldAfterSilver;
}

void Celebration::fire(Blast const& blast, bool left, float height) {
	float const inwards = left ? 1.0f : -1.0f;
	glmath::vec2 const corner(-0.5f * inwards, 0.5f * height);
	if (blast.kind != Kind::CONFETTI) {
		m_particles.launchStars(corner, glmath::vec2(inwards, height), blast.colors.front(), blast.count);
		return;
	}
	ParticleSystem::Cannon cannon;
	cannon.position = corner;
	// Far enough to meet the other cannon's confetti in the middle, and about as high as the screen
	cannon.velocity = glmath::vec2(1.2f * inwards, -1.7f * height / usualHeight);
	cannon.spread = 0.55f;
	cannon.colors = blast.colors;
	m_particles.fire(cannon, blast.count);
}

Celebration::Fired Celebration::update(float seconds, float height) {
	Fired fired;
	if (!(seconds > 0.0f)) return fired;
	seconds = std::min(seconds, maxUpdate);
	fired.explosions = m_particles.update(seconds, 0.5f * height);
	std::erase_if(m_blasts, [&](Blast& blast) {
		blast.delay -= seconds;
		bool const done = blast.delay <= -secondCannonDelay;
		for (bool left: {true, false}) {
			if (left ? blast.leftFired || blast.delay > 0.0f : !done) continue;
			fire(blast, left, height);
			++fired.shots;
			fired.stars = fired.stars || (left && blast.kind != Kind::CONFETTI);
			if (left) blast.leftFired = true;
		}
		return done;
	});
	return fired;
}

void Celebration::clear() {
	m_blasts.clear();
	m_particles.clear();
}
