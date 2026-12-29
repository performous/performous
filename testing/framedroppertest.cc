#include "common.hh"

#include "game/framedropper.hh"

namespace {
	using Action = FrameDropper::Action;

	/// Plays in real time from position 100 while frames arrive at the given speed (1.0 = as fast as they play), starting this
	/// late. Returns when (in seconds) the first frame with that action arrived, or -1 if none did.
	double firstTime(Action action, double speed, double late, double duration) {
		FrameDropper dropper;
		constexpr double step = 0.04;
		for (double t = 0.0; t < duration; t += step) {
			if (dropper.next(100.0 - late + speed * t, 100.0 + t, Time(clockDur(Seconds(t)))) == action) return t;
		}
		return -1.0;
	}
}

TEST(UnitTest_FrameDropper, shows_frames_ahead_of_time) {
	FrameDropper dropper;
	EXPECT_EQ(Action::SHOW, dropper.next(5.0, 4.0, Time()));
	EXPECT_EQ(Action::SHOW, dropper.next(5.0, 5.0, Time()));
	EXPECT_FALSE(dropper.behind());
}

TEST(UnitTest_FrameDropper, shows_late_frames_while_visible) {
	FrameDropper dropper;
	EXPECT_EQ(Action::SHOW, dropper.next(5.0, 5.39, Time()));
	EXPECT_EQ(Action::DROP, dropper.next(5.0, 5.41, Time()));
}

TEST(UnitTest_FrameDropper, stays_behind_until_caught_up) {
	FrameDropper dropper;
	dropper.next(5.0, 5.05, Time());
	EXPECT_FALSE(dropper.behind());
	dropper.next(5.0, 5.15, Time());
	EXPECT_TRUE(dropper.behind());
	dropper.next(5.1, 5.15, Time());
	EXPECT_TRUE(dropper.behind());
	dropper.next(5.2, 5.15, Time());
	EXPECT_FALSE(dropper.behind());
}

TEST(UnitTest_FrameDropper, jumps_when_too_slow) {
	EXPECT_NEAR(2.0, firstTime(Action::JUMP, 0.9, 0.5, 10.0), 0.1);  // Falling further behind
	EXPECT_NEAR(2.0, firstTime(Action::JUMP, 1.0, 0.5, 10.0), 0.1);  // Would stay hidden forever
}

TEST(UnitTest_FrameDropper, does_not_jump_while_catching_up) {
	// E.g. after a seek, when decoding has to start from a keyframe long before the position
	EXPECT_EQ(-1.0, firstTime(Action::JUMP, 3.0, 60.0, 60.0));
	EXPECT_NEAR(29.8, firstTime(Action::SHOW, 3.0, 60.0, 60.0), 0.1);
}

TEST(UnitTest_FrameDropper, reset_forgets_the_past) {
	FrameDropper dropper;
	EXPECT_EQ(Action::DROP, dropper.next(5.0, 6.0, Time()));
	dropper.reset();
	EXPECT_FALSE(dropper.behind());
	EXPECT_EQ(Action::DROP, dropper.next(5.0, 6.0, Time(3s)));  // Not a jump: hidden only since now
}
