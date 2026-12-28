#include "confetti.hh"

#include "audio.hh"
#include "fs.hh"
#include "graphic/video_driver.hh"
#include "graphic/window.hh"
#include "texture.hh"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>

namespace {
	/// A sample that is played again starts over, so there are a few for the cannons to take turns with
	constexpr unsigned pops = 4;
	std::string const shimmer = "confetti shimmer";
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

	/// A solid star with five points. Each point has a light and a dark side, so that it looks like shiny foil as it spins.
	void addStar(glutil::VertexArray& va, Particle const& p) {
		constexpr unsigned corners = 10;  // Points and the notches between them
		constexpr float notch = 0.45f;  // Distance of a notch from the center, when that of a point is 1
		auto const color = seenColor(p);
		glmath::vec4 const light = glmath::mix(color, glmath::vec4(p.opacity()), 0.35);
		glmath::vec4 const dark(0.6f * color.r, 0.6f * color.g, 0.6f * color.b, color.a);
		auto const corner = [&p](unsigned i) {
			float const angle = p.angle + static_cast<float>(i) * (6.2831853f / corners);
			float const distance = 0.5f * p.size * (i % 2 == 0 ? 1.0f : notch);
			return p.position + distance * glmath::vec2(std::cos(angle), std::sin(angle));
		};
		for (unsigned i = 0; i < corners; ++i) {
			auto const& side = i % 2 == 0 ? light : dark;
			for (glmath::vec2 const& v: {p.position, corner(i), corner(i + 1)}) va.color(side).vertex(v.x, v.y);
		}
	}

	/// A cross of light with four thin points and a soft glow, brightest in the center
	void addSparkle(glutil::VertexArray& va, Particle const& p) {
		auto const color = seenColor(p);
		glmath::vec4 const center = glmath::mix(color, glmath::vec4(p.opacity()), 0.6);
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
	audio.loadSample(shimmer, findFile("sounds/confetti_shimmer.ogg"), volumeSetting);
}

void Confetti::playSounds(Audio& audio, Celebration::Fired const& fired) {
	for (unsigned i = 0; i < std::min(fired.shots, pops); ++i) {
		audio.playSample(popName(m_nextPop));
		m_nextPop = (m_nextPop + 1) % pops;
	}
	if (fired.shimmer) audio.playSample(shimmer);
}

void Confetti::draw(Window& window, Audio& audio) {
	auto const now = animclock::now();
	float const seconds = static_cast<float>(Seconds(now - m_time).count());
	m_time = now;
	if (m_celebration.empty()) return;
	playSounds(audio, m_celebration.update(seconds, virtH()));

	glutil::GLErrorChecker glerror("Confetti::draw");
	for (auto* va: {&m_paper, &m_stars, &m_sparkles}) va->clear();
	for (Particle const& p: m_celebration.particles().particles()) {
		switch (p.kind) {
			case Particle::Kind::CONFETTI: addQuad(m_paper, p); break;
			case Particle::Kind::STAR: addStar(m_stars, p); break;
			case Particle::Kind::SPARKLE: addSparkle(m_sparkles, p); break;
		}
	}
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // The colors are premultiplied
	{
		UseShader shader(getShader(window, "color"));
		m_paper.draw(GL_TRIANGLES);
		m_stars.draw(GL_TRIANGLES);
		glBlendFunc(GL_ONE, GL_ONE);  // Sparkles add light
		m_sparkles.draw(GL_TRIANGLES);
	}
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);  // As Window::view() sets it
}
