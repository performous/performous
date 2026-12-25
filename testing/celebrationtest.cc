#include "common.hh"

#include "game/celebration.hh"

#include <algorithm>

namespace {
	constexpr float height = 0.5625f;
	constexpr float frame = 1.0f / 60.0f;

	struct Totals {
		unsigned shots = 0;
		unsigned shimmers = 0;
		std::size_t most = 0; ///< Most particles in the air at once
	};

	Totals run(Celebration& celebration, float seconds) {
		Totals totals;
		for (float t = 0.0f; t < seconds; t += frame) {
			auto const fired = celebration.update(frame, height);
			totals.shots += fired.shots;
			totals.shimmers += fired.shimmer;
			totals.most = std::max(totals.most, celebration.particles().size());
		}
		return totals;
	}

	Totals show(float size) {
		Celebration celebration(1);
		celebration.add(size, Color(1.0f, 0.0f, 0.0f));
		return run(celebration, 5.0f);
	}
}

TEST(Celebration, NoSizeIsNoCelebration) {
	Celebration celebration(1);
	EXPECT_TRUE(celebration.empty());
	celebration.add(0.0f, Color());
	EXPECT_TRUE(celebration.empty());
	EXPECT_EQ(run(celebration, 1.0f).shots, 0u);
}

TEST(Celebration, ABiggerOneShootsMore) {
	auto const small = show(0.15f), medium = show(0.4f), big = show(1.0f);
	EXPECT_EQ(small.shots, 4u);
	EXPECT_EQ(big.shots, 16u);
	EXPECT_LT(small.shots, medium.shots);
	EXPECT_LT(medium.shots, big.shots);
	EXPECT_LT(3 * small.most, medium.most);
	EXPECT_LT(2 * medium.most, big.most);
	EXPECT_EQ(small.shimmers, 1u);
	EXPECT_EQ(big.shimmers, 2u);
}

TEST(Celebration, EvenASmallOneHasStarsAndSparkles) {
	Celebration celebration(1);
	celebration.add(0.1f, Color());
	run(celebration, 1.5f);
	auto const& particles = celebration.particles().particles();
	for (auto kind: {Particle::Kind::CONFETTI, Particle::Kind::STAR, Particle::Kind::SPARKLE})
		EXPECT_GE(std::count_if(particles.begin(), particles.end(), [kind](Particle const& p) { return p.kind == kind; }), 10);
}

TEST(Celebration, WaitsForTheScoreWindow) {
	Celebration celebration(1);
	celebration.add(1.0f, Color());
	EXPECT_FALSE(celebration.empty());
	EXPECT_EQ(run(celebration, 0.3f).shots, 0u);
	EXPECT_GT(run(celebration, 0.3f).shots, 0u);
}

TEST(Celebration, ConfettiFallsLongAfterTheLastShotAndThenItIsOver) {
	Celebration celebration(1);
	celebration.add(1.0f, Color());
	run(celebration, 5.0f);  // As long as the score window is shown
	EXPECT_GT(celebration.particles().size(), 200u);
	run(celebration, 15.0f);
	EXPECT_TRUE(celebration.empty());
}

TEST(Celebration, ConfettiCoversTheWholeScreen) {
	Celebration celebration(1);
	celebration.add(1.0f, Color());
	run(celebration, 4.0f);
	auto const& particles = celebration.particles().particles();
	for (int column = 0; column < 10; ++column) {  // Each tenth of the width gets its share
		float const left = -0.5f + 0.1f * static_cast<float>(column);
		auto const found = std::count_if(particles.begin(), particles.end(), [left](Particle const& p) {
			return p.position.x >= left && p.position.x < left + 0.1f;
		});
		EXPECT_GT(static_cast<std::size_t>(found) * 30, particles.size()) << "from x = " << left;
	}
}

TEST(Celebration, EveryPlayerGetsAShow) {
	Celebration celebration(1);
	celebration.add(1.0f, Color(1.0f, 0.0f, 0.0f));
	celebration.add(1.0f, Color(0.0f, 0.0f, 1.0f));
	EXPECT_EQ(run(celebration, 5.0f).shots, 32u);
	auto const& particles = celebration.particles().particles();
	for (Color const& color: {Color(1.0f, 0.0f, 0.0f), Color(0.0f, 0.0f, 1.0f)})
		EXPECT_TRUE(std::any_of(particles.begin(), particles.end(), [&](Particle const& p) { return p.color == color; }));
}

TEST(Celebration, ALongPauseSkipsNothing) {
	Celebration celebration(1);
	celebration.add(1.0f, Color());
	EXPECT_EQ(celebration.update(60.0f, height).shots, 0u);
	EXPECT_EQ(run(celebration, 5.0f).shots, 16u);
}

TEST(Celebration, ClearStopsAtOnce) {
	Celebration celebration(1);
	celebration.add(1.0f, Color());
	run(celebration, 1.0f);
	celebration.clear();
	EXPECT_TRUE(celebration.empty());
	EXPECT_EQ(run(celebration, 5.0f).shots, 0u);
}
