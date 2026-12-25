#include "common.hh"

#include "game/particles.hh"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <vector>

namespace {
	constexpr float bottom = 0.28f;  // About the lower edge of a 16:9 screen, in screen widths from its center
	constexpr float frame = 1.0f / 60.0f;
	using Kind = Particle::Kind;

	ParticleSystem::Cannon cannon() {
		ParticleSystem::Cannon c;
		c.position = glmath::vec2(-0.45f, bottom);
		c.velocity = glmath::vec2(0.5f, -1.4f);
		return c;
	}

	void run(ParticleSystem& system, float seconds, float step = frame) {
		for (int i = 0, n = static_cast<int>(std::lround(seconds / step)); i < n; ++i) system.update(step, bottom);
	}

	float length(glmath::vec2 const& v) { return std::hypot(v.x, v.y); }
}

TEST(Particles, FireAddsThemAtTheCannon) {
	ParticleSystem system(1);
	EXPECT_TRUE(system.empty());
	system.fire(cannon(), Kind::CONFETTI, 50);
	ASSERT_EQ(system.size(), 50u);
	for (auto const& p: system.particles()) {
		EXPECT_EQ(p.kind, Kind::CONFETTI);
		EXPECT_EQ(p.position, cannon().position);
	}
	system.clear();
	EXPECT_TRUE(system.empty());
}

TEST(Particles, FireStaysWithinTheSpreadAndSpeed) {
	ParticleSystem system(1);
	auto const c = cannon();
	system.fire(c, Kind::STAR, 500);
	for (auto const& p: system.particles()) {
		float const cosine = (p.velocity.x * c.velocity.x + p.velocity.y * c.velocity.y) / (length(p.velocity) * length(c.velocity));
		EXPECT_GE(cosine, std::cos(c.spread) - 1e-4f);
		EXPECT_LE(length(p.velocity), length(c.velocity) + 1e-4f);
	}
}

TEST(Particles, FireStopsAtTheCapacity) {
	ParticleSystem system(1);
	system.fire(cannon(), Kind::CONFETTI, ParticleSystem::CAPACITY - 1);
	system.fire(cannon(), Kind::STAR, 10);
	EXPECT_EQ(system.size(), ParticleSystem::CAPACITY);
	system.fire(cannon(), Kind::STAR, 10);
	EXPECT_EQ(system.size(), ParticleSystem::CAPACITY);
}

TEST(Particles, ColorsComeFromTheCannon) {
	ParticleSystem system(1);
	system.fire(cannon(), Kind::CONFETTI, 1);
	EXPECT_EQ(system.particles()[0].color, Color());  // White without any colors
	system.clear();

	auto c = cannon();
	c.colors = {Color(1.0f, 0.0f, 0.0f), Color(0.0f, 0.0f, 1.0f)};
	system.fire(c, Kind::CONFETTI, 100);
	std::set<float> reds;
	for (auto const& p: system.particles()) {
		EXPECT_TRUE(p.color == c.colors[0] || p.color == c.colors[1]);
		reds.insert(p.color.r);
	}
	EXPECT_EQ(reds.size(), 2u);
}

TEST(Particles, ConfettiShootsUpThenFallsMuchSlower) {
	ParticleSystem system(1);
	system.fire(cannon(), Kind::CONFETTI, 200);
	run(system, 0.2f);
	for (auto const& p: system.particles()) EXPECT_LT(p.velocity.y, 0.0f);
	run(system, 2.3f);
	ASSERT_FALSE(system.empty());
	for (auto const& p: system.particles()) {
		EXPECT_GT(p.velocity.y, 0.0f);
		EXPECT_LT(p.velocity.y, 0.3f);  // The shot was up to 1.5
	}
}

TEST(Particles, ConfettiTakesSecondsToFallAndThenIsGone) {
	ParticleSystem system(1);
	auto c = cannon();
	c.position.y = -bottom;  // From the top of the screen
	c.velocity = glmath::vec2(0.0f);
	system.fire(c, Kind::CONFETTI, 300);
	run(system, 3.5f);
	EXPECT_EQ(system.size(), 300u);
	run(system, 8.0f);
	EXPECT_TRUE(system.empty());
}

TEST(Particles, ConfettiSwaysToBothSides) {
	ParticleSystem system(1);
	auto c = cannon();
	c.position.y = -bottom;
	c.velocity = glmath::vec2(0.0f);
	system.fire(c, Kind::CONFETTI, 100);
	std::vector<float> least(100, 0.0f), most(100, 0.0f);
	for (int i = 0; i < 210; ++i) {
		system.update(frame, bottom);
		ASSERT_EQ(system.size(), 100u);  // So each index stays the same piece
		for (std::size_t p = 0; p < 100; ++p) {
			least[p] = std::min(least[p], system.particles()[p].velocity.x);
			most[p] = std::max(most[p], system.particles()[p].velocity.x);
		}
	}
	for (std::size_t p = 0; p < 100; ++p) {
		EXPECT_LT(least[p], -0.01f);
		EXPECT_GT(most[p], 0.01f);
	}
}

TEST(Particles, PaperFallsFasterEdgeOnThanFlat) {
	ParticleSystem system(1);
	Particle flat, edge;
	edge.tumble = 0.5f * pi;
	EXPECT_NEAR(flat.flatness(), 1.0f, 1e-5f);
	EXPECT_NEAR(edge.flatness(), 0.0f, 1e-5f);
	EXPECT_GT(flat.brightness(), 1.0f);  // Glints
	EXPECT_NEAR(edge.brightness(), 0.5f, 1e-5f);

	// The falling speed goes up and down as the pieces tumble
	auto c = cannon();
	c.position.y = -bottom;
	c.velocity = glmath::vec2(0.0f);
	system.fire(c, Kind::CONFETTI, 1);
	run(system, 1.5f);
	float slowest = 1.0f, fastest = 0.0f;
	for (int i = 0; i < 90; ++i) {
		system.update(frame, bottom);
		ASSERT_EQ(system.size(), 1u);
		slowest = std::min(slowest, system.particles()[0].velocity.y);
		fastest = std::max(fastest, system.particles()[0].velocity.y);
	}
	EXPECT_GT(fastest, 1.1f * slowest);
}

TEST(Particles, SparklesFadeOutInTheAir) {
	ParticleSystem system(1);
	system.fire(cannon(), Kind::SPARKLE, 100);
	run(system, 1.4f);
	EXPECT_EQ(system.size(), 100u);  // Long enough to be seen well away from the cannon
	for (auto const& p: system.particles()) {
		EXPECT_GE(p.opacity(), 0.0f);
		EXPECT_LE(p.opacity(), 1.0f);
	}
	run(system, 2.7f);
	EXPECT_TRUE(system.empty());
}

TEST(Particles, StarsAndSparklesAreNotLostInTheConfetti) {
	ParticleSystem system(1);
	system.fire(cannon(), Kind::CONFETTI, 200);
	system.fire(cannon(), Kind::STAR, 200);
	system.fire(cannon(), Kind::SPARKLE, 200);
	float largestPaper = 0.0f, smallestOther = 1.0f;
	for (auto const& p: system.particles()) {
		if (p.kind == Kind::CONFETTI) largestPaper = std::max(largestPaper, p.size);
		else smallestOther = std::min(smallestOther, p.size);
	}
	EXPECT_GT(smallestOther, largestPaper);
}

TEST(Particles, CornersFollowTheAngleAndTheTumble) {
	Particle star;
	star.kind = Kind::STAR;
	star.size = 2.0f;
	auto corners = star.corners();
	EXPECT_NEAR(corners[0].x, -1.0f, 1e-5f);
	EXPECT_NEAR(corners[0].y, -1.0f, 1e-5f);
	EXPECT_NEAR(corners[3].x, 1.0f, 1e-5f);
	EXPECT_NEAR(corners[3].y, 1.0f, 1e-5f);
	star.angle = 0.5f * pi;
	corners = star.corners();
	EXPECT_NEAR(corners[0].x, 1.0f, 1e-5f);
	EXPECT_NEAR(corners[0].y, -1.0f, 1e-5f);

	Particle paper;
	paper.size = 2.0f;
	paper.tumble = 0.5f * pi;  // Edge-on: only a line is left
	corners = paper.corners();
	EXPECT_NEAR(corners[0].y, corners[2].y, 1e-5f);
	EXPECT_NEAR(corners[1].x - corners[0].x, 2.0f, 1e-5f);
}

TEST(Particles, LooksTheSameAtAnyFrameRate) {
	ParticleSystem slow(7), fast(7);
	slow.fire(cannon(), Kind::CONFETTI, 100);
	fast.fire(cannon(), Kind::CONFETTI, 100);
	run(slow, 1.0f, 1.0f / 20.0f);
	run(fast, 1.0f, 1.0f / 200.0f);
	ASSERT_EQ(slow.size(), fast.size());
	for (std::size_t i = 0; i < slow.size(); ++i)
		EXPECT_LT(length(slow.particles()[i].position - fast.particles()[i].position), 0.01f);
}

TEST(Particles, ALongPauseDoesNotMakeThemJump) {
	ParticleSystem paused(7), running(7);
	paused.fire(cannon(), Kind::CONFETTI, 20);
	running.fire(cannon(), Kind::CONFETTI, 20);
	paused.update(30.0f, bottom);
	running.update(0.1f, bottom);
	ASSERT_EQ(paused.size(), 20u);
	for (std::size_t i = 0; i < 20; ++i)
		EXPECT_EQ(paused.particles()[i].position, running.particles()[i].position);
}

TEST(Particles, NoTimeMovesNothing) {
	ParticleSystem system(1);
	system.fire(cannon(), Kind::STAR, 1);
	system.update(0.0f, bottom);
	system.update(-1.0f, bottom);
	system.update(std::numeric_limits<float>::quiet_NaN(), bottom);
	ASSERT_EQ(system.size(), 1u);
	EXPECT_EQ(system.particles()[0].position, cannon().position);
}
