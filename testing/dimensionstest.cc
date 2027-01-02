#include "common.hh"
#include "mock_window.hh"

#include "game/graphic/dimensions.hh"
#include "game/graphic/window.hh"
#include "game/util.hh"

#include <cmath>

namespace {
	constexpr float kDefaultVirtH = 720.0f / 1280.0f;  // 0.5625

	float visualAR(Dimensions const& dim) {
		return dim.w().adjustedValue() / dim.h().adjustedValue();
	}
}

TEST(UnitTest_Dimensions, DefaultStateHasNoSize) {
	Dimensions dim;
	EXPECT_FALSE(dim.hasSize());
	EXPECT_FALSE(dim.hasExplicitSize());
	EXPECT_EQ(dim.w(), XScreenPos(0.0f));
	EXPECT_EQ(dim.h(), YScreenPos(0.0f));
	EXPECT_TRUE(almostEqual(dim.ar(), 0.0f));
}

TEST(UnitTest_Dimensions, AnchoringAndBounds) {
	Dimensions dim;
	dim.stretch(0.4f, 0.2f);

	dim.middle(0.1f).center(-0.1f);
	EXPECT_EQ(dim.x1(), XScreenPos(-0.1f));
	EXPECT_EQ(dim.x2(), XScreenPos(0.3f));
	EXPECT_EQ(dim.xc(), XScreenPos(0.1f));
	EXPECT_EQ(dim.y1(), YScreenPos(-0.2f));
	EXPECT_EQ(dim.y2(), YScreenPos(0.0f));
	EXPECT_EQ(dim.yc(), YScreenPos(-0.1f));

	dim.screenLeft(0.05f).screenTop(0.02f);
	EXPECT_EQ(dim.x1(), XScreenPos(-0.45f));
	EXPECT_EQ(dim.y1(), YScreenPos(-0.48f));

	// keepAnchor preserves the screen edge anchor
	dim.right(0.0f, true).bottom(0.0f, true);
	EXPECT_EQ(dim.x2(), XScreenPos(-0.5f));
	EXPECT_EQ(dim.y2(), YScreenPos(-0.5f));

	dim.screenRight(-0.05f).screenBottom(-0.04f);
	EXPECT_EQ(dim.x2(), XScreenPos(0.45f));
	EXPECT_EQ(dim.y2(), YScreenPos(0.46f));

	dim.screenMiddle(0.1f).screenCenter(-0.1f);
	EXPECT_EQ(dim.xc(), XScreenPos(0.1f));
	EXPECT_EQ(dim.yc(), YScreenPos(-0.1f));

	dim.move(-0.2f, 0.15f);
	EXPECT_EQ(dim.xc(), XScreenPos(-0.1f));
	EXPECT_EQ(dim.yc(), YScreenPos(0.05f));
}

TEST(UnitTest_Dimensions, FixedWidthAndFixedHeightPreserveVisualAR) {
	constexpr float ar = 2.0f;

	Dimensions fw(ar);
	fw.fixedWidth(0.5f);
	EXPECT_TRUE(fw.hasSize());
	EXPECT_TRUE(fw.hasExplicitSize());
	EXPECT_EQ(fw.w(), XScreenPos(0.5f));
	EXPECT_EQ(fw.h(), YScreenPos(0.5f / (ar * kDefaultVirtH)));
	EXPECT_TRUE(almostEqual(visualAR(fw), ar));

	Dimensions fh(ar);
	fh.fixedHeight(0.4f);
	EXPECT_TRUE(fh.hasSize());
	EXPECT_TRUE(fh.hasExplicitSize());
	EXPECT_EQ(fh.h(), YScreenPos(0.4f));
	EXPECT_EQ(fh.w(), XScreenPos(0.4f * ar * kDefaultVirtH));
	EXPECT_TRUE(almostEqual(visualAR(fh), ar));
}

TEST(UnitTest_Dimensions, StretchAndFourArgCtorExplicitMode) {
	Dimensions stretched(2.0f);
	stretched.stretch(0.5f, 0.25f);
	EXPECT_TRUE(stretched.hasSize());
	EXPECT_TRUE(stretched.hasExplicitSize());
	EXPECT_TRUE(almostEqual(stretched.ar(), 0.5f / (0.25f * kDefaultVirtH)));

	Dimensions rect(XScreenPos(-0.2f), YScreenPos(-0.1f), XScreenPos(0.4f), YScreenPos(0.2f));
	EXPECT_TRUE(rect.hasSize());
	EXPECT_TRUE(rect.hasExplicitSize());
	EXPECT_EQ(rect.x1(), XScreenPos(-0.2f));
	EXPECT_EQ(rect.y1(), YScreenPos(-0.1f));
	EXPECT_EQ(rect.w(), XScreenPos(0.4f));
	EXPECT_EQ(rect.h(), YScreenPos(0.2f));
	EXPECT_TRUE(almostEqual(rect.ar(), 0.4f / (0.2f * kDefaultVirtH)));

	{
		ScopedMockWindow win(1024.0f, 768.0f);
		EXPECT_EQ(stretched.w(), XScreenPos(0.5f));
		EXPECT_EQ(stretched.h(), YScreenPos(0.25f));
		EXPECT_EQ(rect.w(), XScreenPos(0.4f));
		EXPECT_EQ(rect.h(), YScreenPos(0.2f));
	}

	// Zero-width / zero-height explicit rects (e.g. drawCropped 0% progress bar)
	Dimensions zeroW(XScreenPos(0.0f), YScreenPos(0.0f), XScreenPos(0.0f), YScreenPos(0.2f));
	Dimensions zeroH(XScreenPos(0.0f), YScreenPos(0.0f), XScreenPos(0.2f), YScreenPos(0.0f));
	EXPECT_TRUE(std::isfinite(zeroW.ar()));
	EXPECT_TRUE(std::isfinite(zeroH.ar()));
	EXPECT_TRUE(almostEqual(zeroW.ar(), 0.0f));
	EXPECT_TRUE(almostEqual(zeroH.ar(), 0.0f));
}

TEST(UnitTest_Dimensions, FitInsidePreservesAspectRatio) {
	// Landscape inside square container: width-limited
	Dimensions landscape(2.0f);
	landscape.fitInside(0.5f, 0.5f);
	EXPECT_TRUE(landscape.hasSize());
	EXPECT_TRUE(landscape.hasExplicitSize());
	EXPECT_EQ(landscape.w(), XScreenPos(0.5f));
	EXPECT_TRUE(almostEqual(visualAR(landscape), 2.0f));
	EXPECT_LE(landscape.h(), YScreenPos(0.5f));

	// Portrait inside wide container: height-limited
	Dimensions portrait(0.5f);
	portrait.fitInside(0.8f, 0.4f);
	EXPECT_EQ(portrait.h(), YScreenPos(0.4f));
	EXPECT_TRUE(almostEqual(visualAR(portrait), 0.5f));
	EXPECT_LE(portrait.w(), XScreenPos(0.8f));
}

TEST(UnitTest_Dimensions, FitInsideClampsOversizedContainerButFitOutsideDoesNot) {
	// Square visual AR = 1.0 in 16:9 screen: baseW = 0.5625, baseH = 1.0
	Dimensions inside(1.0f);
	inside.fitInside(2.0f, 2.0f);
	EXPECT_EQ(inside.h(), YScreenPos(1.0f));
	EXPECT_EQ(inside.w(), XScreenPos(kDefaultVirtH));
	EXPECT_TRUE(almostEqual(visualAR(inside), 1.0f));

	Dimensions outside(1.0f);
	outside.fitOutside(2.0f, 2.0f);
	EXPECT_EQ(outside.w(), XScreenPos(2.0f));
	EXPECT_EQ(outside.h(), YScreenPos(2.0f / kDefaultVirtH));
	EXPECT_TRUE(almostEqual(visualAR(outside), 1.0f));
}

TEST(UnitTest_Dimensions, FitOnExplicitDimensionsScalesProportionally) {
	Dimensions inside;
	inside.stretch(0.4f, 0.2f).fitInside(0.8f, 0.8f);
	EXPECT_EQ(inside.w(), XScreenPos(0.8f));
	EXPECT_EQ(inside.h(), YScreenPos(0.4f));

	Dimensions clamped;
	clamped.stretch(0.4f, 0.2f).fitInside(2.0f, 2.0f);
	EXPECT_EQ(clamped.w(), XScreenPos(1.0f));
	EXPECT_EQ(clamped.h(), YScreenPos(0.5f));

	Dimensions outside;
	outside.stretch(0.4f, 0.2f).fitOutside(2.0f, 2.0f);
	EXPECT_EQ(outside.w(), XScreenPos(4.0f));
	EXPECT_EQ(outside.h(), YScreenPos(2.0f));
}

TEST(UnitTest_Dimensions, DeferredAspectRatioResolvesWhenArArrives) {
	constexpr float ar = 1.5f;

	Dimensions fw;
	fw.fixedWidth(0.3f);
	EXPECT_EQ(fw.w(), XScreenPos(0.3f));
	fw.ar(ar);
	EXPECT_TRUE(almostEqual(visualAR(fw), ar));

	Dimensions fh;
	fh.fixedHeight(0.3f);
	EXPECT_EQ(fh.h(), YScreenPos(0.3f));
	fh.ar(ar);
	EXPECT_TRUE(almostEqual(visualAR(fh), ar));

	Dimensions fi;
	fi.fitInside(0.6f, 0.6f);
	fi.ar(ar);
	EXPECT_TRUE(almostEqual(visualAR(fi), ar));
	EXPECT_LE(fi.w(), XScreenPos(0.6f));
	EXPECT_LE(fi.h(), YScreenPos(0.6f));

	Dimensions fo;
	fo.fitOutside(0.6f, 0.6f);
	fo.ar(ar);
	EXPECT_TRUE(almostEqual(visualAR(fo), ar));
	EXPECT_GE(fo.w(), XScreenPos(0.6f));
	EXPECT_GE(fo.h(), YScreenPos(0.6f));
}

TEST(UnitTest_Dimensions, AutoSizeFromPixelsScalesByLogicalWidthAndMaxCap) {
	Dimensions dim;
	dim.autoSizeFromPixels(320.0f, 160.0f, 1.0f, 0.0f, XScreenPos(0.5f));
	EXPECT_TRUE(dim.hasSize());
	EXPECT_FALSE(dim.hasExplicitSize());
	EXPECT_EQ(dim.w(), XScreenPos(320.0f / 1280.0f));
	EXPECT_TRUE(almostEqual(visualAR(dim), 2.0f));

	// renderScale reduces logical width
	dim.autoSizeFromPixels(640.0f, 320.0f, 2.0f, 0.0f, XScreenPos(0.5f));
	EXPECT_EQ(dim.w(), XScreenPos(320.0f / 1280.0f));

	// maxWidth caps natural width
	dim.autoSizeFromPixels(2000.0f, 500.0f, 1.0f, 0.0f, XScreenPos(0.5f));
	EXPECT_EQ(dim.w(), XScreenPos(0.5f));
	EXPECT_TRUE(almostEqual(visualAR(dim), 4.0f));

	// arOverride replaces pixel ratio
	dim.autoSizeFromPixels(320.0f, 160.0f, 1.0f, 1.0f, XScreenPos(1.0f));
	EXPECT_TRUE(almostEqual(dim.ar(), 1.0f));
	EXPECT_TRUE(almostEqual(visualAR(dim), 1.0f));

	// Invalid parameters are ignored
	Dimensions before = dim;
	dim.autoSizeFromPixels(0.0f, 160.0f);
	dim.autoSizeFromPixels(320.0f, -1.0f);
	dim.autoSizeFromPixels(320.0f, 160.0f, 0.0f);
	dim.autoSizeFromPixels(320.0f, 160.0f, 1.0f, 0.0f, XScreenPos(0.0f));
	EXPECT_EQ(dim.w(), before.w());
	EXPECT_EQ(dim.h(), before.h());
	EXPECT_TRUE(almostEqual(dim.ar(), before.ar()));
}

TEST(UnitTest_Dimensions, AutoSizeFromPixelsPreservesExplicitCallerSize) {
	Dimensions fh;
	fh.fixedHeight(0.25f);
	fh.autoSizeFromPixels(400.0f, 200.0f);
	EXPECT_TRUE(fh.hasExplicitSize());
	EXPECT_EQ(fh.h(), YScreenPos(0.25f));
	EXPECT_TRUE(almostEqual(visualAR(fh), 2.0f));

	Dimensions fi;
	fi.fitInside(0.6f, 0.4f);
	fi.autoSizeFromPixels(400.0f, 200.0f);
	EXPECT_TRUE(fi.hasExplicitSize());
	EXPECT_TRUE(almostEqual(visualAR(fi), 2.0f));
	EXPECT_LE(fi.w(), XScreenPos(0.6f));
	EXPECT_LE(fi.h(), YScreenPos(0.4f));

	Dimensions stretched;
	stretched.stretch(0.5f, 0.3f);
	stretched.autoSizeFromPixels(400.0f, 200.0f);
	EXPECT_TRUE(stretched.hasExplicitSize());
	EXPECT_EQ(stretched.w(), XScreenPos(0.5f));
	EXPECT_EQ(stretched.h(), YScreenPos(0.3f));
}

TEST(UnitTest_Dimensions, LazyReResolutionOnAspectRatioChange) {
	constexpr float ar = 16.0f / 9.0f;

	Dimensions fw(ar);
	fw.fixedWidth(0.5f);
	Dimensions fh(ar);
	fh.fixedHeight(0.4f);
	Dimensions fi(ar);
	fi.fitInside(0.8f, 0.8f);
	Dimensions fo(ar);
	fo.fitOutside(0.8f, 0.8f);
	Dimensions autoDim;
	autoDim.autoSizeFromPixels(320.0f, 180.0f);
	Dimensions explicitDim;
	explicitDim.stretch(0.5f, 0.25f);

	// Touch initial sizes at 1280x720
	EXPECT_TRUE(almostEqual(visualAR(fw), ar));
	EXPECT_TRUE(almostEqual(visualAR(fh), ar));
	EXPECT_TRUE(almostEqual(visualAR(fi), ar));
	EXPECT_TRUE(almostEqual(visualAR(fo), ar));
	EXPECT_EQ(autoDim.w(), XScreenPos(320.0f / 1280.0f));

	// Switch to 4:3 (1024x768)
	ScopedMockWindow win(1024.0f, 768.0f);
	EXPECT_EQ(fw.w(), XScreenPos(0.5f));
	EXPECT_TRUE(almostEqual(visualAR(fw), ar));
	EXPECT_EQ(fh.h(), YScreenPos(0.4f));
	EXPECT_TRUE(almostEqual(visualAR(fh), ar));
	EXPECT_TRUE(almostEqual(visualAR(fi), ar));
	EXPECT_TRUE(almostEqual(visualAR(fo), ar));
	EXPECT_EQ(autoDim.w(), XScreenPos(320.0f / 1024.0f));
	EXPECT_TRUE(almostEqual(visualAR(autoDim), ar));

	// Explicit stretch remains raw-fraction invariant
	EXPECT_EQ(explicitDim.w(), XScreenPos(0.5f));
	EXPECT_EQ(explicitDim.h(), YScreenPos(0.25f));
}

TEST(UnitTest_Dimensions, AutoSizeReResolvesOnConstantAspectRatioResize) {
	Dimensions dim;
	dim.autoSizeFromPixels(320.0f, 160.0f);
	EXPECT_EQ(dim.w(), XScreenPos(320.0f / 1280.0f));

	// 1920x1080 has the exact same virtH (0.5625) as 1280x720
	ScopedMockWindow win(1920.0f, 1080.0f);
	EXPECT_EQ(dim.w(), XScreenPos(320.0f / 1920.0f));
	EXPECT_TRUE(almostEqual(visualAR(dim), 2.0f));
}

TEST(UnitTest_Dimensions, AutoSizeReResolvesOnHiDPIScaleChange) {
	Dimensions dim;
	{
		ScopedMockWindow win(2560.0f, 1440.0f, 1.0f);
		dim.autoSizeFromPixels(320.0f, 160.0f);
		EXPECT_EQ(dim.w(), XScreenPos(320.0f / 2560.0f));
		EXPECT_TRUE(almostEqual(visualAR(dim), 2.0f));
	}
	{
		ScopedMockWindow win(2560.0f, 1440.0f, 2.0f);
		EXPECT_EQ(dim.w(), XScreenPos(320.0f / 1280.0f));
		EXPECT_TRUE(almostEqual(visualAR(dim), 2.0f));
	}
}

TEST(UnitTest_Dimensions, AutoSizeDeferredDuringPreWindowInit) {
	Dimensions dim;
	{
		ScopedMockWindow win(0.0f, 0.0f, 1.0f);
		dim.autoSizeFromPixels(320.0f, 160.0f);
		EXPECT_TRUE(isfinite(dim.w()));
		EXPECT_TRUE(isfinite(dim.h()));
		EXPECT_EQ(dim.w(), XScreenPos(0.0f));
		EXPECT_EQ(dim.h(), YScreenPos(0.0f));
	}

	EXPECT_EQ(dim.w(), XScreenPos(320.0f / 1280.0f));
	EXPECT_TRUE(almostEqual(visualAR(dim), 2.0f));
}
