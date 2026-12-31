#include "common.hh"

#include "game/celebration.hh"

#include <algorithm>

namespace {
	constexpr float height = 0.5625f;
	constexpr float frame = 1.0f / 60.0f;

	using Stars = Celebration::Stars;
	using Kind = Particle::Kind;

	struct Totals {
		unsigned shots = 0;
		unsigned stars = 0; ///< Blasts of stars
		std::size_t most = 0; ///< Most particles in the air at once
	};

	Totals run(Celebration& celebration, float seconds) {
		Totals totals;
		for (float t = 0.0f; t < seconds; t += frame) {
			auto const fired = celebration.update(frame, height);
			totals.shots += fired.shots;
			totals.stars += fired.stars;
			totals.most = std::max(totals.most, celebration.particles().size());
		}
		return totals;
	}

	std::size_t count(Celebration const& celebration, Kind kind) {
		auto const& all = celebration.particles().particles();
		return static_cast<std::size_t>(std::count_if(all.begin(), all.end(), [kind](Particle const& p) { return p.kind == kind; }));
	}

	Totals show(float size) {
		Celebration celebration(1);
		celebration.addConfetti(size, Color(1.0f, 0.0f, 0.0f));
		return run(celebration, 5.0f);
	}
}

TEST(Celebration, NoSizeIsNoCelebration) {
	Celebration celebration(1);
	EXPECT_TRUE(celebration.empty());
	celebration.addConfetti(0.0f, Color());
	EXPECT_TRUE(celebration.empty());
	EXPECT_EQ(run(celebration, 1.0f).shots, 0u);
}

TEST(Celebration, ABiggerOneShootsMoreInOneBlast) {
	auto const small = show(0.15f), medium = show(0.4f), big = show(1.0f);
	for (auto const& totals: {small, medium, big}) {
		EXPECT_EQ(totals.shots, 2u);  // One from each corner
		EXPECT_EQ(totals.stars, 0u);
	}
	EXPECT_LT(2 * small.most, medium.most);
	EXPECT_LT(2 * medium.most, big.most);
}

TEST(Celebration, ConfettiHasNoStarsOrSparkles) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	run(celebration, 1.5f);
	EXPECT_GT(count(celebration, Kind::CONFETTI), 1000u);
	EXPECT_EQ(count(celebration, Kind::CONFETTI), celebration.particles().size());
}

TEST(Celebration, WaitsForTheScoreWindow) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	EXPECT_FALSE(celebration.empty());
	EXPECT_EQ(run(celebration, 0.3f).shots, 0u);
	EXPECT_GT(run(celebration, 0.3f).shots, 0u);
}

TEST(Celebration, ConfettiFallsLongAfterTheBlastAndThenItIsOver) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	run(celebration, 5.0f);  // As long as the score window is shown
	EXPECT_GT(celebration.particles().size(), 200u);
	run(celebration, 15.0f);
	EXPECT_TRUE(celebration.empty());
}

TEST(Celebration, ConfettiCoversTheWholeScreen) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	run(celebration, 3.0f);
	auto const& particles = celebration.particles().particles();
	for (int column = 0; column < 10; ++column) {  // Each tenth of the width gets its share
		float const left = -0.5f + 0.1f * static_cast<float>(column);
		auto const found = std::count_if(particles.begin(), particles.end(), [left](Particle const& p) {
			return p.position.x >= left && p.position.x < left + 0.1f;
		});
		EXPECT_GT(static_cast<std::size_t>(found) * 30, particles.size()) << "from x = " << left;
	}
}

TEST(Celebration, AllPlayersShareOneBlast) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color(1.0f, 0.0f, 0.0f));
	celebration.addConfetti(0.3f, Color(0.0f, 0.0f, 1.0f));
	auto const totals = run(celebration, 1.0f);
	EXPECT_EQ(totals.shots, 2u);
	EXPECT_EQ(totals.most, show(1.0f).most);  // As big as the best one
	auto const& particles = celebration.particles().particles();
	for (Color const& color: {Color(1.0f, 0.0f, 0.0f), Color(0.0f, 0.0f, 1.0f)})
		EXPECT_TRUE(std::any_of(particles.begin(), particles.end(), [&](Particle const& p) { return p.color == color; }));
}

TEST(Celebration, StarsComeInOneBlastOfOneColor) {
	for (Stars stars: {Stars::SILVER, Stars::GOLD}) {
		Celebration celebration(1);
		celebration.addStars(stars);
		celebration.addStars(stars);  // E.g. for a second player
		std::size_t most = 0;
		unsigned shots = 0;
		for (float t = 0.0f; t < 1.6f; t += frame) {
			shots += celebration.update(frame, height).shots;
			most = std::max(most, count(celebration, Kind::STAR));
		}
		EXPECT_EQ(shots, 2u);
		EXPECT_GT(most, 30u);
		EXPECT_LT(most, 60u);
		EXPECT_EQ(count(celebration, Kind::CONFETTI), 0u);
		auto const& particles = celebration.particles().particles();
		ASSERT_FALSE(particles.empty());
		for (auto const& p: particles) EXPECT_EQ(p.color, particles[0].color);
		if (stars == Stars::GOLD) EXPECT_GT(particles[0].color.r, 5.0f * particles[0].color.b);
		else EXPECT_LT(particles[0].color.r, particles[0].color.b);
	}
}

TEST(Celebration, ConfettiAndBothKindsOfStarsHaveABlastEach) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	celebration.addStars(Stars::GOLD);
	celebration.addStars(Stars::SILVER);
	auto const totals = run(celebration, 8.0f);
	EXPECT_EQ(totals.shots, 6u);
	EXPECT_EQ(totals.stars, 2u);
	EXPECT_LT(totals.most, ParticleSystem::CAPACITY);  // So nothing is left out
}

TEST(Celebration, SilverGoesBeforeGold) {
	for (bool goldFirst: {true, false}) {  // In whichever order they are added
		Celebration celebration(1);
		celebration.addStars(goldFirst ? Stars::GOLD : Stars::SILVER);
		celebration.addStars(goldFirst ? Stars::SILVER : Stars::GOLD);
		while (celebration.particles().empty()) celebration.update(frame, height);
		Color const first = celebration.particles().particles()[0].color;
		EXPECT_LT(first.r, first.b);
		run(celebration, 0.4f);
		for (auto const& p: celebration.particles().particles()) EXPECT_EQ(p.color, first);
		run(celebration, 0.4f);
		auto const& particles = celebration.particles().particles();
		EXPECT_TRUE(std::any_of(particles.begin(), particles.end(), [](Particle const& p) { return p.color.r > 5.0f * p.color.b; }));
	}
}

TEST(Celebration, ALongPauseSkipsNothing) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	EXPECT_EQ(celebration.update(60.0f, height).shots, 0u);
	EXPECT_EQ(run(celebration, 5.0f).shots, 2u);
}

TEST(Celebration, ClearStopsAtOnce) {
	Celebration celebration(1);
	celebration.addConfetti(1.0f, Color());
	celebration.addStars(Stars::GOLD);
	run(celebration, 0.45f);
	celebration.clear();
	EXPECT_TRUE(celebration.empty());
	EXPECT_EQ(run(celebration, 5.0f).shots, 0u);
}
