#include "particles.hh"

#include <algorithm>
#include <cmath>

namespace {
	constexpr float turn = 6.2831853f;
	constexpr float maxUpdate = 0.1f; ///< Longest time to move on in one update
	constexpr float maxStep = 1.0f / 120.0f; ///< Short enough for the tumbling and swaying to look the same at any frame rate
	constexpr float confettiAspect = 0.6f; ///< Short side / long side

	/// Paper falls fast edge-on and slowly when flat. The average over a tumble is close to 1.
	float fallFactor(Particle const& p) {
		return p.kind == Particle::Kind::CONFETTI ? 1.7f - 1.1f * p.flatness() : 1.0f;
	}

	void move(Particle& p, float t) {
		p.age += t;
		p.angle += p.spin * t;
		p.tumble += p.tumbleSpeed * t;
		p.sway += p.swayRate * t;
		// The air pulls the particle towards this velocity, so a fast shot slows down quickly and then flutters
		glmath::vec2 const target(p.swaySpeed * std::sin(p.sway), p.fallSpeed * fallFactor(p));
		float const kept = std::exp(-p.drag * t);
		p.velocity = target + kept * (p.velocity - target);
		p.position += t * p.velocity;
	}
}

float Particle::flatness() const { return std::abs(std::cos(tumble)); }

float Particle::brightness() const {
	if (kind != Kind::CONFETTI) return 1.0f;
	float const flat = flatness();
	return 0.5f + 0.5f * flat + 0.5f * std::pow(flat, 16.0f);
}

float Particle::opacity() const {
	if (kind != Kind::SPARKLE) return 1.0f;
	if (age >= lifetime) return 0.0f;
	float const flash = 0.5f + 0.5f * std::sin(sway);
	float const left = 1.0f - age / lifetime;
	return (0.2f + 0.8f * flash * flash) * std::min(1.0f, 3.0f * left);  // Only the last third of its life fades
}

std::array<glmath::vec2, 4> Particle::corners() const {
	bool const paper = kind == Kind::CONFETTI;
	glmath::vec2 const direction(std::cos(angle), std::sin(angle));
	glmath::vec2 const along = 0.5f * size * direction;
	// Tumbling is about the long side, so the short side is what gets narrower
	glmath::vec2 const across = 0.5f * size * (paper ? confettiAspect * std::cos(tumble) : 1.0f) * glmath::vec2(-direction.y, direction.x);
	return {position - along - across, position + along - across, position - along + across, position + along + across};
}

float ParticleSystem::random(float min, float max) {
	return std::uniform_real_distribution<float>(min, max)(m_random);
}

void ParticleSystem::fire(Cannon const& cannon, Particle::Kind kind, std::size_t count) {
	count = std::min(count, CAPACITY - std::min(CAPACITY, m_particles.size()));
	m_particles.reserve(m_particles.size() + count);
	for (std::size_t i = 0; i < count; ++i) {
		Particle p;
		p.kind = kind;
		p.position = cannon.position;
		// Different speeds spread them over the height of the shot
		float const speed = random(0.35f, 1.0f);
		float const turned = random(-cannon.spread, cannon.spread);
		float const c = std::cos(turned), s = std::sin(turned);
		glmath::vec2 const& v = cannon.velocity;
		p.velocity = speed * glmath::vec2(c * v.x - s * v.y, s * v.x + c * v.y);
		if (!cannon.colors.empty())
			p.color = cannon.colors[std::uniform_int_distribution<std::size_t>(0, cannon.colors.size() - 1)(m_random)];
		p.angle = random(0.0f, turn);
		p.sway = random(0.0f, turn);
		float const side = random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;  // Which way it turns
		switch (kind) {
			case Particle::Kind::CONFETTI:
				p.size = random(0.008f, 0.014f);
				p.drag = random(2.2f, 3.0f);
				p.fallSpeed = random(0.07f, 0.13f);
				p.spin = side * random(0.2f, 1.5f);
				p.tumble = random(0.0f, turn);
				p.tumbleSpeed = side * random(4.0f, 9.0f);
				p.swayRate = random(1.5f, 3.0f);
				p.swaySpeed = random(0.05f, 0.11f);
				break;
			case Particle::Kind::STAR:
				p.size = random(0.02f, 0.038f);  // Much bigger than the paper, or they are lost in it
				p.drag = random(1.8f, 2.4f);
				p.fallSpeed = random(0.1f, 0.16f);
				p.spin = side * random(1.5f, 4.0f);
				break;
			case Particle::Kind::SPARKLE:
				p.size = random(0.015f, 0.035f);
				p.drag = random(1.8f, 3.2f);
				p.fallSpeed = random(0.02f, 0.06f);
				p.swayRate = random(5.0f, 11.0f);  // How fast it twinkles: swaySpeed is 0, so it does not sway
				p.lifetime = random(1.5f, 4.0f);  // Long enough to twinkle all over the screen while the paper falls
				break;
		}
		m_particles.push_back(p);
	}
}

void ParticleSystem::update(float seconds, float bottom) {
	if (!(seconds > 0.0f)) return;  // Also if it is NaN
	seconds = std::min(seconds, maxUpdate);
	int const steps = static_cast<int>(std::ceil(seconds / maxStep));
	float const step = seconds / static_cast<float>(steps);
	for (Particle& p: m_particles)
		for (int i = 0; i < steps; ++i) move(p, step);
	// Going up from below the bottom is fine: cannons may stand just outside of the screen
	std::erase_if(m_particles, [bottom](Particle const& p) {
		return p.age >= p.lifetime || (p.velocity.y > 0.0f && p.position.y - p.size > bottom);
	});
}
