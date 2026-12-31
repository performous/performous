#include "confetti.hh"

#include "audio.hh"
#include "fs.hh"
#include "graphic/video_driver.hh"
#include "graphic/window.hh"
#include "texture.hh"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace {
	/// A sample that is played again starts over, so there are a few for the cannons to take turns with
	constexpr unsigned pops = 4;
	std::string const crackle = "confetti crackle"; ///< Of the sparkles that the stars leave behind
	constexpr float turn = 6.2831853f;
	std::string const volumeSetting = "audio/music_volume"; ///< Turning off the fail sounds does not silence a celebration

	std::string popName(unsigned i) { return fmt::format("confetti pop{}", i + 1); }

	/// The color of a particle as it is seen now, premultiplied
	glmath::vec4 seenColor(Particle const& p) {
		float const light = p.brightness();
		float const shade = std::min(light, 1.0f);
		float const glint = std::max(light - 1.0f, 0.0f);  // White, or it would not show on a pure color
		return p.opacity() * glmath::vec4(shade * p.color.r + glint, shade * p.color.g + glint, shade * p.color.b + glint, 1.0f);
	}

	/// All particles of a kind are drawn at once, so everything is made of separate triangles
	void addQuad(glutil::VertexArray& va, Particle const& p) {
		auto const corners = p.corners();
		auto const color = seenColor(p);
		for (unsigned i: {0u, 1u, 2u, 2u, 1u, 3u})
			va.color(color).vertex(corners[i].x, corners[i].y);
	}

	glmath::vec2 circlePoint(float angle) { return glmath::vec2(std::cos(angle), std::sin(angle)); }

	/// A star with five points that spins about its center. It is of one color, that gets lighter towards the edges.
	/// The light around it (a halo in the shape of the star, and a wider round one) is what makes it look glowing.
	void addStar(glutil::VertexArray& stars, glutil::VertexArray& glow, Particle const& p) {
		constexpr unsigned corners = 10;  // Points and the notches between them
		constexpr float notch = 0.45f;  // Distance of a notch from the center, when that of a point is 1
		constexpr float step = turn / corners;
		glmath::vec4 const color(p.color.r, p.color.g, p.color.b, 1.0f);
		glmath::vec4 const edge = glmath::mix(color, glmath::vec4(1.0f), 0.7f);
		glmath::vec4 const nothing(0.0f);
		float const radius = 0.5f * p.size;
		auto const triangle = [&p](glutil::VertexArray& va, std::initializer_list<std::pair<glmath::vec4, glmath::vec2>> vertices) {
			for (auto const& [shade, offset]: vertices) va.color(shade).vertex(p.position.x + offset.x, p.position.y + offset.y);
		};
		// A ring around the center, that fades from one shade to the other
		auto const ring = [&](glmath::vec4 const& in, glmath::vec2 const& in1, glmath::vec2 const& in2, glmath::vec4 const& out, glmath::vec2 const& out1, glmath::vec2 const& out2) {
			triangle(glow, {{in, in1}, {out, out1}, {in, in2}});
			triangle(glow, {{in, in2}, {out, out1}, {out, out2}});
		};
		glmath::vec2 const middle(0.0f);
		for (unsigned i = 0; i < corners; ++i) {
			glmath::vec2 const a = radius * circlePoint(p.angle + static_cast<float>(i) * step);
			glmath::vec2 const b = radius * circlePoint(p.angle + static_cast<float>(i + 1) * step);
			float const lengthA = i % 2 == 0 ? 1.0f : notch;
			float const lengthB = i % 2 == 0 ? notch : 1.0f;
			triangle(stars, {{color, middle}, {edge, lengthA * a}, {edge, lengthB * b}});
			ring(0.8f * color, lengthA * a, lengthB * b, nothing, (lengthA + 0.35f) * a, (lengthB + 0.35f) * b);
			// Light fades fast at first and slowly further out, so that there is no visible end to it
			ring(0.22f * color, middle, middle, 0.09f * color, 1.2f * a, 1.2f * b);
			ring(0.09f * color, 1.2f * a, 1.2f * b, 0.018f * color, 2.1f * a, 2.1f * b);
			ring(0.018f * color, 2.1f * a, 2.1f * b, nothing, 3.2f * a, 3.2f * b);
		}
	}

	/// A cross of light with four thin points and a soft glow, brightest in the center
	void addSparkle(glutil::VertexArray& va, Particle const& p) {
		auto const color = seenColor(p);
		glmath::vec4 const center = glmath::mix(color, glmath::vec4(p.opacity()), 0.35);
		glmath::vec4 const nothing(0.0f);
		auto const c = p.corners();
		for (unsigned i: {0u, 1u, 2u, 3u}) {
			glmath::vec2 const point = c[i] - p.position;
			glmath::vec2 const across(-point.y, point.x);
			auto const add = [&](glmath::vec4 const& shade, glmath::vec2 const& offset) {
				va.color(shade).vertex(p.position.x + offset.x, p.position.y + offset.y);
			};
			add(nothing, point);
			add(center, 0.12f * across);
			add(center, -0.12f * across);
			// A quarter of the glow
			add(0.5f * color, glmath::vec2(0.0f));
			add(nothing, 0.45f * point);
			add(nothing, 0.45f * across);
		}
	}
}

Confetti::Confetti(): m_time(animclock::now()) {}

void Confetti::loadSamples(Audio& audio) {
	for (unsigned i = 0; i < pops; ++i) audio.loadSample(popName(i), findFile(fmt::format("sounds/confetti_pop{}.ogg", i + 1)), volumeSetting);
	audio.loadSample(crackle, findFile("sounds/confetti_shimmer.ogg"), volumeSetting);
}

void Confetti::playSounds(Audio& audio, Celebration::Fired const& fired) {
	for (unsigned i = 0; i < std::min(fired.shots + fired.explosions, pops); ++i) {
		audio.playSample(popName(m_nextPop));
		m_nextPop = (m_nextPop + 1) % pops;
	}
	if (fired.stars) audio.playSample(crackle);
}

void Confetti::draw(Window& window, Audio& audio) {
	auto const now = animclock::now();
	float const seconds = static_cast<float>(Seconds(now - m_time).count());
	m_time = now;
	if (m_celebration.empty()) return;
	playSounds(audio, m_celebration.update(seconds, virtH()));

	glutil::GLErrorChecker glerror("Confetti::draw");
	for (auto* va: {&m_paper, &m_stars, &m_glow, &m_sparkles}) va->clear();
	for (Particle const& p: m_celebration.particles().particles()) {
		switch (p.kind) {
			case Particle::Kind::CONFETTI: addQuad(m_paper, p); break;
			case Particle::Kind::STAR: addStar(m_stars, m_glow, p); break;
			case Particle::Kind::SPARKLE: addSparkle(m_sparkles, p); break;
		}
	}
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // The colors are premultiplied
	{
		UseShader shader(getShader(window, "color"));
		m_paper.draw(GL_TRIANGLES);
		glBlendFunc(GL_ONE, GL_ONE);  // Sparkles and the glow of the stars add light
		m_glow.draw(GL_TRIANGLES);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		m_stars.draw(GL_TRIANGLES);  // Over their own glow, which would wash them out
		glBlendFunc(GL_ONE, GL_ONE);
		m_sparkles.draw(GL_TRIANGLES);
	}
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);  // As Window::view() sets it
}
