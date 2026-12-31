#include "particles.hh"

#include <algorithm>
#include <cmath>

namespace {
	constexpr float turn = 6.2831853f;
	constexpr float maxUpdate = 0.1f; ///< Longest time to move on in one update
	constexpr float maxStep = 1.0f / 120.0f; ///< Short enough for the tumbling and swaying to look the same at any frame rate
	constexpr float confettiAspect = 0.6f; ///< Short side / long side
	constexpr float starGravity = 2.8f; ///< In screen heights/s^2: a star that just reaches the top is back down after 1.7 s
	constexpr float tallFlights = 0.18f; ///< Share of the stars that go far above the screen
	constexpr float duds = 0.02f; ///< Share of the stars that explode on their way: there is one in about half of the blasts
	constexpr float trailInterval = 1.0f / 45.0f; ///< Seconds between the sparkles that a star leaves behind
	constexpr unsigned explosionSparkles = 90;

	/// Paper falls fast edge-on and slowly when flat. The average over a tumble is close to 1.
	float fallFactor(Particle const& p) {
		return p.kind == Particle::Kind::CONFETTI ? 1.7f - 1.1f * p.flatness() : 1.0f;
	}

	void move(Particle& p, float t) {
		p.age += t;
		p.angle += p.spin * t;
		if (p.kind == Particle::Kind::STAR) {
			p.position += t * p.velocity + glmath::vec2(0.0f, 0.5f * p.gravity * t * t);
			p.velocity.y += p.gravity * t;
			return;
		}
		p.tumble += p.tumbleSpeed * t;
		p.sway += p.swayRate * t;
		// The air pulls the particle towards this velocity, so a fast shot slows down quickly and then flutters
		glmath::vec2 const target(p.swaySpeed * std::sin(p.sway), p.fallSpeed * fallFactor(p));
		float const kept = std::exp(-p.drag * t);
		p.velocity = target + kept * (p.velocity - target);
		p.position += t * p.velocity;
	}

	bool goneForGood(Particle const& p, float bottom) {
		if (p.age >= p.lifetime) return true;
		// Going up from below the bottom is fine: cannons may stand just outside of the screen
		if (p.velocity.y > 0.0f && p.position.y - p.size > bottom) return true;
		// Nothing stops a star, so once it is past a side it does not come back. Above the top it does.
		return p.kind == Particle::Kind::STAR && std::abs(p.position.x) - 2.0f * p.size > 0.5f && p.position.x * p.velocity.x > 0.0f;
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

float ParticleSystem::bell(float mean, float deviation) {
	std::normal_distribution<float> distribution(mean, deviation);
	for (;;) {
		float const value = distribution(m_random);
		if (std::abs(value - mean) <= 2.5f * deviation) return value;
	}
}

void ParticleSystem::fire(Cannon const& cannon, std::size_t count) {
	count = std::min(count, CAPACITY - std::min(CAPACITY, m_particles.size()));
	m_particles.reserve(m_particles.size() + count);
	for (std::size_t i = 0; i < count; ++i) {
		Particle p;
		p.position = cannon.position;
		// Different speeds spread them over the height of the shot
		float const speed = random(0.35f, 1.0f);
		float const turned = random(-cannon.spread, cannon.spread);
		float const c = std::cos(turned), s = std::sin(turned);
		glmath::vec2 const& v = cannon.velocity;
		p.velocity = speed * glmath::vec2(c * v.x - s * v.y, s * v.x + c * v.y);
		if (!cannon.colors.empty())
			p.color = cannon.colors[std::uniform_int_distribution<std::size_t>(0, cannon.colors.size() - 1)(m_random)];
		float const side = random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;  // Which way it turns
		p.size = random(0.008f, 0.014f);
		p.drag = random(2.2f, 3.0f);
		p.fallSpeed = random(0.07f, 0.13f);
		p.angle = random(0.0f, turn);
		p.spin = side * random(0.2f, 1.5f);
		p.tumble = random(0.0f, turn);
		p.tumbleSpeed = side * random(4.0f, 9.0f);
		p.sway = random(0.0f, turn);
		p.swayRate = random(1.5f, 3.0f);
		p.swaySpeed = random(0.05f, 0.11f);
		m_particles.push_back(p);
	}
}

void ParticleSystem::launchStars(glmath::vec2 const& position, glmath::vec2 const& reach, Color const& color, std::size_t count) {
	count = std::min(count, CAPACITY - std::min(CAPACITY, m_particles.size()));
	m_particles.reserve(m_particles.size() + count);
	for (std::size_t i = 0; i < count; ++i) {
		Particle p;
		p.kind = Particle::Kind::STAR;
		p.position = position;
		p.color = color;
		p.size = bell(0.036f, 0.009f);  // Always bigger than the paper
		p.angle = random(0.0f, turn);
		p.spin = (random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f) * random(2.0f, 8.0f);
		p.gravity = starGravity * reach.y;
		p.nextSparkle = random(0.0f, trailInterval);

		// Choose where it goes, and from that how fast it has to start. Distances are in widths and heights of the screen.
		float const kind = random(0.0f, 1.0f);
		if (kind < duds) {
			// The explosion can be anywhere, but is mostly within the middle 60% of the screen: on the way up or, more often, down
			float const distance = 0.5f + bell(0.0f, 0.16f);
			float const height = 0.5f + bell(0.0f, 0.16f);
			float const past = random(-0.08f, 0.25f);  // How far it has come down from its highest point, or has still to go up
			float const speed = std::sqrt(2.0f * starGravity * (height + std::abs(past)));
			p.lifetime = (speed + std::copysign(std::sqrt(2.0f * starGravity * std::abs(past)), past)) / starGravity;
			p.velocity = glmath::vec2(distance * reach.x / p.lifetime, -speed * reach.y);
		} else {
			bool const tall = kind > 1.0f - tallFlights;
			float const height = tall ? random(1.3f, 2.2f) : random(0.4f, 1.05f);
			float const distance = tall ? random(0.6f, 0.95f) : random(0.2f, 1.2f);
			float const speed = std::sqrt(2.0f * starGravity * height);
			float const flight = 2.0f * speed / starGravity;
			p.velocity = glmath::vec2(distance * reach.x / flight, -speed * reach.y);
		}
		m_particles.push_back(p);
	}
}

void ParticleSystem::addSparkle(Particle const& p) {
	if (m_particles.size() + m_new.size() < CAPACITY) m_new.push_back(p);
}

void ParticleSystem::leaveTrail(Particle& star, float seconds, float top) {
	for (star.nextSparkle -= seconds; star.nextSparkle <= 0.0f; star.nextSparkle += trailInterval) {
		if (star.position.y + star.size < top) continue;  // Nobody would see it
		Particle p;
		p.kind = Particle::Kind::SPARKLE;
		p.color = star.color;
		p.position = star.position + 0.25f * star.size * glmath::vec2(random(-1.0f, 1.0f), random(-1.0f, 1.0f));
		// It is left behind, so it gets only a little of the speed of the star
		p.velocity = random(0.05f, 0.2f) * star.velocity + 0.06f * glmath::vec2(random(-1.0f, 1.0f), random(-1.0f, 1.0f));
		p.size = star.size * random(0.2f, 0.55f);
		p.drag = random(2.0f, 4.0f);
		p.fallSpeed = random(0.08f, 0.2f);
		p.angle = random(0.0f, turn);
		p.sway = random(0.0f, turn);
		p.swayRate = random(15.0f, 35.0f);  // Fast enough to look like crackling
		p.lifetime = random(0.5f, 1.3f);
		addSparkle(p);
	}
}

void ParticleSystem::explode(Particle const& star) {
	Particle p;
	p.kind = Particle::Kind::SPARKLE;
	p.color = star.color;
	p.position = star.position;
	// A short flash
	p.size = 3.0f * star.size;
	p.sway = 0.25f * turn;  // At its brightest, and it stays so
	p.lifetime = 0.25f;
	p.fallSpeed = 0.0f;
	addSparkle(p);
	for (unsigned i = 0; i < explosionSparkles; ++i) {
		float const direction = random(0.0f, turn);
		// Most of them are near the edge of the ball, as in fireworks
		float const speed = 0.55f * std::sqrt(random(0.05f, 1.0f));
		p.velocity = 0.3f * star.velocity + speed * glmath::vec2(std::cos(direction), std::sin(direction));
		p.size = bell(0.014f, 0.003f);
		p.drag = random(2.5f, 3.5f);
		p.fallSpeed = random(0.08f, 0.16f);
		p.angle = random(0.0f, turn);
		p.sway = random(0.0f, turn);
		p.swayRate = random(12.0f, 30.0f);
		p.lifetime = random(0.8f, 1.8f);
		addSparkle(p);
	}
}

unsigned ParticleSystem::update(float seconds, float bottom) {
	if (!(seconds > 0.0f)) return 0;  // Also if it is NaN
	seconds = std::min(seconds, maxUpdate);
	int const steps = static_cast<int>(std::ceil(seconds / maxStep));
	float const step = seconds / static_cast<float>(steps);
	unsigned explosions = 0;
	m_new.clear();
	for (Particle& p: m_particles) {
		bool const star = p.kind == Particle::Kind::STAR;
		for (int i = 0; i < steps && p.age < p.lifetime; ++i) {
			move(p, step);
			if (star) leaveTrail(p, step, -bottom);
		}
		if (star && p.age >= p.lifetime) {
			explode(p);
			++explosions;
		}
	}
	std::erase_if(m_particles, [bottom](Particle const& p) { return goneForGood(p, bottom); });
	m_particles.insert(m_particles.end(), m_new.begin(), m_new.end());
	return explosions;
}
