#include "common.hh"

#include "game/videoframe.hh"

#include <algorithm>
#include <cmath>

namespace {
	/// Convert a colour as the shader does. All values are 0-255.
	testing::AssertionResult converts(YuvStandard standard, bool fullRange, glmath::vec3 yuv, glmath::vec3 expected) {
		glmath::vec4 const rgb = yuvToRgb(standard, fullRange) * glmath::vec4(yuv / 255.0f, 1.0f);
		bool ok = true;
		auto result = testing::AssertionFailure() << "got RGB";
		for (int i = 0; i < 3; ++i) {
			float const value = std::clamp(rgb[i], 0.0f, 1.0f) * 255.0f;
			ok &= std::abs(value - expected[i]) <= 1.5f;  // YUV values are rounded, so the colour is not exact
			result << " " << value;
		}
		return ok ? testing::AssertionSuccess() : result;
	}
}

TEST(VideoFrame, limitedRangeGreys) {
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {16, 128, 128}, {0, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {126, 128, 128}, {128, 128, 128}));
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {235, 128, 128}, {255, 255, 255}));
}

TEST(VideoFrame, limitedRangeIsClampedOutsideBlackAndWhite) {
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {0, 128, 128}, {0, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {255, 128, 128}, {255, 255, 255}));
}

TEST(VideoFrame, limitedRangeColours) {
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {81, 90, 240}, {255, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {145, 54, 34}, {0, 255, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, false, {41, 240, 110}, {0, 0, 255}));
}

TEST(VideoFrame, fullRangeGreys) {
	EXPECT_TRUE(converts(YuvStandard::BT601, true, {0, 128, 128}, {0, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, true, {128, 128, 128}, {128, 128, 128}));
	EXPECT_TRUE(converts(YuvStandard::BT601, true, {255, 128, 128}, {255, 255, 255}));
}

TEST(VideoFrame, fullRangeColours) {
	EXPECT_TRUE(converts(YuvStandard::BT601, true, {76, 85, 255}, {255, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, true, {150, 44, 21}, {0, 255, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT601, true, {29, 255, 107}, {0, 0, 255}));
}

TEST(VideoFrame, hdColours) {
	EXPECT_TRUE(converts(YuvStandard::BT709, false, {63, 102, 240}, {255, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT709, false, {173, 42, 26}, {0, 255, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT709, false, {32, 240, 118}, {0, 0, 255}));
}

TEST(VideoFrame, wideGamutColours) {
	EXPECT_TRUE(converts(YuvStandard::BT2020, false, {74, 97, 240}, {255, 0, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT2020, false, {164, 47, 25}, {0, 255, 0}));
	EXPECT_TRUE(converts(YuvStandard::BT2020, false, {29, 240, 119}, {0, 0, 255}));
}

TEST(VideoFrame, greysAreTheSameInAllStandards) {
	for (auto standard : {YuvStandard::BT601, YuvStandard::BT709, YuvStandard::BT2020}) {
		EXPECT_TRUE(converts(standard, false, {16, 128, 128}, {0, 0, 0}));
		EXPECT_TRUE(converts(standard, false, {126, 128, 128}, {128, 128, 128}));
		EXPECT_TRUE(converts(standard, false, {235, 128, 128}, {255, 255, 255}));
	}
}

TEST(VideoFrame, isEmptyWithoutData) {
	VideoFrame frame;
	EXPECT_TRUE(frame.empty());
	frame.buffer = std::make_shared<int>();
	EXPECT_FALSE(frame.empty());
}
