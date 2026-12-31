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

	glmath::vec2 const corner(-0.5f, bottom);
	glmath::vec2 const reach(1.0f, 2.0f * bottom); ///< To the right, over the whole screen
	Color const gold(1.0f, 0.5f, 0.03f);

	void run(ParticleSystem& system, float seconds, float step = frame) {
		for (int i = 0, n = static_cast<int>(std::lround(seconds / step)); i < n; ++i) system.update(step, bottom);
	}

	std::size_t count(ParticleSystem const& system, Kind kind) {
		auto const& all = system.particles();
		return static_cast<std::size_t>(std::count_if(all.begin(), all.end(), [kind](Particle const& p) { return p.kind == kind; }));
	}

	float length(glmath::vec2 const& v) { return std::hypot(v.x, v.y); }
}

TEST(Particles, FireAddsThemAtTheCannon) {
	ParticleSystem system(1);
	EXPECT_TRUE(system.empty());
	system.fire(cannon(), 50);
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
	system.fire(c, 500);
	for (auto const& p: system.particles()) {
		float const cosine = (p.velocity.x * c.velocity.x + p.velocity.y * c.velocity.y) / (length(p.velocity) * length(c.velocity));
		EXPECT_GE(cosine, std::cos(c.spread) - 1e-4f);
		EXPECT_LE(length(p.velocity), length(c.velocity) + 1e-4f);
	}
}

TEST(Particles, FireStopsAtTheCapacity) {
	ParticleSystem system(1);
	system.fire(cannon(), ParticleSystem::CAPACITY - 1);
	system.launchStars(corner, reach, gold, 10);
	EXPECT_EQ(system.size(), ParticleSystem::CAPACITY);
	system.fire(cannon(), 10);
	EXPECT_EQ(system.size(), ParticleSystem::CAPACITY);
	run(system, 0.2f);  // The star leaves no trail when there is no room for it
	EXPECT_LE(system.size(), ParticleSystem::CAPACITY);
}

TEST(Particles, ColorsComeFromTheCannon) {
	ParticleSystem system(1);
	system.fire(cannon(), 1);
	EXPECT_EQ(system.particles()[0].color, Color());  // White without any colors
	system.clear();

	auto c = cannon();
	c.colors = {Color(1.0f, 0.0f, 0.0f), Color(0.0f, 0.0f, 1.0f)};
	system.fire(c, 100);
	std::set<float> reds;
	for (auto const& p: system.particles()) {
		EXPECT_TRUE(p.color == c.colors[0] || p.color == c.colors[1]);
		reds.insert(p.color.r);
	}
	EXPECT_EQ(reds.size(), 2u);
}

TEST(Particles, ConfettiShootsUpThenFallsMuchSlower) {
	ParticleSystem system(1);
	system.fire(cannon(), 200);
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
	system.fire(c, 300);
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
	system.fire(c, 100);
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
	system.fire(c, 1);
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

TEST(Particles, StarsFlyParabolas) {
	ParticleSystem system(1);
	system.launchStars(corner, reach, gold, 200);
	std::vector<Particle> const start = system.particles();
	run(system, 0.3f);
	auto const& now = system.particles();
	std::set<float> highest, farthest;
	for (std::size_t i = 0; i < start.size(); ++i) {  // The sparkles are added after them
		if (start[i].lifetime < 0.4f) continue;
		ASSERT_EQ(now[i].kind, Kind::STAR);
		float const t = now[i].age;
		EXPECT_NEAR(now[i].position.x, start[i].position.x + t * start[i].velocity.x, 1e-3f);
		EXPECT_NEAR(now[i].position.y, start[i].position.y + t * start[i].velocity.y + 0.5f * t * t * start[i].gravity, 1e-3f);
		EXPECT_NEAR(now[i].angle, start[i].angle + t * start[i].spin, 1e-2f);
		EXPECT_GT(std::abs(start[i].spin), 1.0f);
		highest.insert(start[i].velocity.y);
		farthest.insert(start[i].velocity.x);
	}
	EXPECT_GT(highest.size(), 150u);
	EXPECT_GT(farthest.size(), 150u);
}

TEST(Particles, StarsAreFasterThanConfetti) {
	ParticleSystem system(1);
	system.launchStars(corner, reach, gold, 200);
	run(system, 2.6f);  // Even those that went far above the screen are back down
	EXPECT_EQ(count(system, Kind::STAR), 0u);
	run(system, 1.5f);  // And the last of the trail burns out
	EXPECT_TRUE(system.empty());
}

TEST(Particles, SomeStarsLeaveTheTopAndComeBackOnTheOtherSide) {
	ParticleSystem system(1);
	system.launchStars(corner, reach, gold, 200);
	auto const tall = [](Particle const& p) { return p.kind == Kind::STAR && p.velocity.y * p.velocity.y / (2.0f * p.gravity) > 2.0f * bottom * 1.2f; };
	auto const& all = system.particles();
	std::vector<bool> isTall;
	for (Particle const& p: all) isTall.push_back(tall(p));
	auto const talls = std::count(isTall.begin(), isTall.end(), true);
	EXPECT_GT(talls, 15);
	EXPECT_LT(talls, 60);
	for (std::size_t i = 0; i < isTall.size(); ++i) {
		if (!isTall[i]) continue;
		// Where it comes down through the top of the screen
		Particle const& p = all[i];
		float const speed = -p.velocity.y;
		float const t = (speed + std::sqrt(speed * speed - 2.0f * p.gravity * 2.0f * bottom)) / p.gravity;
		float const x = p.position.x + t * p.velocity.x;
		EXPECT_GT(x, -0.05f);
		EXPECT_LT(x, 0.5f);
	}
}

TEST(Particles, StarSizesFollowABellCurve) {
	ParticleSystem system(1);
	system.launchStars(corner, reach, gold, 2000);
	std::vector<float> sizes;
	for (auto const& p: system.particles()) {
		EXPECT_EQ(p.color, gold);
		EXPECT_GT(p.size, 0.0f);
		sizes.push_back(p.size);
	}
	auto const n = static_cast<float>(sizes.size());
	float mean = 0.0f, variance = 0.0f;
	for (float s: sizes) mean += s / n;
	for (float s: sizes) variance += (s - mean) * (s - mean) / n;
	float const deviation = std::sqrt(variance);
	EXPECT_GT(deviation, 0.15f * mean);
	auto const within = std::count_if(sizes.begin(), sizes.end(), [&](float s) { return std::abs(s - mean) < deviation; });
	EXPECT_NEAR(static_cast<float>(within) / n, 0.68f, 0.05f);  // An even spread would have 0.58
	EXPECT_GT(*std::min_element(sizes.begin(), sizes.end()), 0.0f);
}

TEST(Particles, StarsLeaveATrailOfPulsingSparkles) {
	ParticleSystem system(1);
	system.launchStars(corner, reach, gold, 20);
	run(system, 0.5f);
	EXPECT_GT(count(system, Kind::SPARKLE), 200u);
	float least = 1.0f, most = 0.0f;
	for (auto const& p: system.particles()) {
		if (p.kind != Kind::SPARKLE) continue;
		EXPECT_EQ(p.color, gold);
		EXPECT_GT(p.swayRate, 10.0f);
		least = std::min(least, p.opacity());
		most = std::max(most, p.opacity());
	}
	EXPECT_LT(least, 0.3f);
	EXPECT_GT(most, 0.9f);
	run(system, 0.2f);
	std::size_t falling = 0, sparkles = 0;
	for (auto const& p: system.particles()) {
		if (p.kind != Kind::SPARKLE || p.age < 0.5f) continue;
		++sparkles;
		falling += p.velocity.y > 0.0f;
	}
	EXPECT_GT(sparkles, 0u);
	EXPECT_GT(2 * falling, sparkles);
}

TEST(Particles, AFewStarsExplodeMostlyInTheMiddleOfTheScreen) {
	ParticleSystem system(1);
	system.launchStars(corner, reach, gold, 5000);
	std::vector<glmath::vec2> places;
	for (auto const& p: system.particles()) {
		if (p.lifetime == std::numeric_limits<float>::infinity()) continue;
		float const t = p.lifetime;
		places.push_back(p.position + t * p.velocity + glmath::vec2(0.0f, 0.5f * p.gravity * t * t));
	}
	EXPECT_GT(places.size(), 50u);
	EXPECT_LT(places.size(), 200u);
	std::size_t middle = 0;
	std::set<float> columns;
	for (auto const& p: places) {
		EXPECT_LT(std::abs(p.x), 0.5f);
		EXPECT_LT(std::abs(p.y), bottom);
		middle += std::abs(p.x) < 0.3f && std::abs(p.y) < 0.6f * bottom;
		columns.insert(p.x);
	}
	EXPECT_GT(4 * middle, 3 * places.size());
	EXPECT_EQ(columns.size(), places.size());  // All at different places
}

TEST(Particles, AnExplosionIsABurstOfSparkles) {
	ParticleSystem system(1);
	std::size_t expected = 0;
	while (expected == 0) {  // Until there is one that explodes
		system.clear();
		system.launchStars(corner, reach, gold, 20);
		for (auto const& p: system.particles()) expected += p.lifetime < 10.0f;
	}
	unsigned explosions = 0;
	std::size_t burst = 0;
	for (float t = 0.0f; t < 3.0f; t += frame) {
		auto const before = count(system, Kind::SPARKLE);
		auto const now = system.update(frame, bottom);
		if (now > 0) burst = std::max(burst, count(system, Kind::SPARKLE) - before);
		explosions += now;
	}
	EXPECT_EQ(explosions, expected);
	EXPECT_GT(burst, 50u);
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
	slow.fire(cannon(), 100);
	fast.fire(cannon(), 100);
	run(slow, 1.0f, 1.0f / 20.0f);
	run(fast, 1.0f, 1.0f / 200.0f);
	ASSERT_EQ(slow.size(), fast.size());
	for (std::size_t i = 0; i < slow.size(); ++i)
		EXPECT_LT(length(slow.particles()[i].position - fast.particles()[i].position), 0.01f);
}

TEST(Particles, ALongPauseDoesNotMakeThemJump) {
	ParticleSystem paused(7), running(7);
	paused.fire(cannon(), 20);
	running.fire(cannon(), 20);
	paused.update(30.0f, bottom);
	running.update(0.1f, bottom);
	ASSERT_EQ(paused.size(), 20u);
	for (std::size_t i = 0; i < 20; ++i)
		EXPECT_EQ(paused.particles()[i].position, running.particles()[i].position);
}

TEST(Particles, NoTimeMovesNothing) {
	ParticleSystem system(1);
	system.fire(cannon(), 1);
	system.update(0.0f, bottom);
	system.update(-1.0f, bottom);
	system.update(std::numeric_limits<float>::quiet_NaN(), bottom);
	ASSERT_EQ(system.size(), 1u);
	EXPECT_EQ(system.particles()[0].position, cannon().position);
}
