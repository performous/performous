#pragma once

#include "../log.hh"
#include "screenpos.hh"

#include <fmt/format.h>

#include <string>
#include <string_view>


/// class for geometry stuff
class Dimensions {
  public:
	/** Initialize with aspect ratio but no size, centered at screen center. **/
	Dimensions(float ar_ = 0.0f): m_ar(ar_) {}
	/** Initialize with top-left corner and width & height **/
	Dimensions(XScreenPos x1, YScreenPos y1, XScreenPos w, YScreenPos h): m_sizeMode(SizeMode::EXPLICIT), m_ar(0.0f), m_x(x1), m_y(y1), m_w(w), m_h(h), m_xAnchor(XAnchor::LEFT), m_screenXAnchor(), m_yAnchor(YAnchor::TOP), m_screenYAnchor() {}
	/// This will calculate sizes in screen-coordinates uniformly for whatever it gets fed.
	Dimensions& autoSizeFromPixels(float pxWidth,float pxHeight, float renderScale = 1.0f, float arOverride = 0.0f, XScreenPos maxWidth = XScreenPos(1.0f));
	/// sets middle
	Dimensions& middle(XScreenPos x = 0.0f, bool keepAnchor = false);
	/// sets left
	Dimensions& left(XScreenPos x = 0.0f, bool keepAnchor = false);
	/// sets right
	Dimensions& right(XScreenPos x = 0.0f, bool keepAnchor = false);
	/// sets center
	Dimensions& center(YScreenPos y = 0.0f, bool keepAnchor = false);
	/// sets top
	Dimensions& top(YScreenPos y = 0.0f, bool keepAnchor = false);
	/// sets bottom
	Dimensions& bottom(YScreenPos y = 0.0f, bool keepAnchor = false);
	/// reset aspect ratio and switch to fixed width mode
	Dimensions& ar(float ar);
	/// fixes width
	Dimensions& fixedWidth(XScreenPos w);
	/// fixes height
	Dimensions& fixedHeight(YScreenPos h);
	/// implementation of fit functions.
	Dimensions& fitInternal(XScreenPos w, YScreenPos h, bool outside = false);
	/// fits inside
	Dimensions& fitInside(XScreenPos w = 1.0f, YScreenPos h = 1.0f);
	/// fits outside
	Dimensions& fitOutside(XScreenPos w = 1.0f, YScreenPos h = 1.0f);
	/// stretches dimensions
	Dimensions& stretch(XScreenPos w, YScreenPos h);
	/// fits texture automatically.
	Dimensions& autoFit(float ar_, XScreenPos w, YScreenPos h);
	/// sets screen center
	Dimensions& screenCenter(YScreenPos y = 0.0f);
	/// sets screen top
	Dimensions& screenTop(YScreenPos y = 0.0f);
	/// sets screen bottom
	Dimensions& screenBottom(YScreenPos y = 0.0f);
	/// sets screen middle
	Dimensions& screenMiddle(XScreenPos x = 0.0f);
	/// sets screen left
	Dimensions& screenLeft(XScreenPos x = 0.0f);
	/// sets screen right
	Dimensions& screenRight(XScreenPos x = 0.0f);
	/// move the object without affecting anchoring
	Dimensions& move(XScreenPos x, YScreenPos y);
	/// returns ar
	float ar() const;
	/// returns left
	XScreenPos x1() const;
	/// returns top
	YScreenPos y1() const;
	/// returns right
	XScreenPos x2() const;
	/// returns bottom
	YScreenPos y2() const;
	/// returns x center
	XScreenPos xc() const;
	/// returns y center
	YScreenPos yc() const;
	/// returns widths
	XScreenPos w() const;
	/// returns height
	YScreenPos h() const;
	/// returns whether we have a size, at all.
	bool hasSize() const { return m_sizeMode != SizeMode::NONE; }
	/// returns whether the size has been set explicitly by a caller.
	bool hasExplicitSize() const { return hasSize() && !m_isAutoSize; }
	
	XScreenPos screenX() const;
	YScreenPos screenY() const;

	friend struct fmt::formatter<Dimensions>;
  private:
	enum class SizeMode {
		NONE,
		EXPLICIT,     // stretch() or 4-arg (x1, y1, w, h) constructor: fixed raw screen fractions
		FIXED_WIDTH,  // m_reqW locked; m_h derived from m_ar and Window::virtH()
		FIXED_HEIGHT, // m_reqH locked; m_w derived from m_ar and Window::virtH()
		FIT_INSIDE,   // fitInside(m_reqW, m_reqH)
		FIT_OUTSIDE   // fitOutside(m_reqW, m_reqH)
	};
	SizeMode m_sizeMode = SizeMode::NONE;
	bool m_isAutoSize = false;
	float m_autoLogicalWidth = 0.0f; ///< Logical pixel width from autoSizeFromPixels() (0 if not pixel-auto-sized)
	XScreenPos m_autoMaxWidth = XScreenPos(1.0f); ///< Maximum width cap from autoSizeFromPixels()

	void resolveSize() const;
	void computeFit(XScreenPos reqW, YScreenPos reqH, bool outside, float virtH) const;

	float m_ar = 0.0f; // Intrinsic visual AR only (0.0f when SizeMode::EXPLICIT)

	XScreenPos m_x, m_reqW;
	YScreenPos m_y, m_reqH;

	mutable float m_cachedVirtH = 0.0f;
	mutable float m_cachedLogicalWidth = 0.0f;
	mutable XScreenPos m_w;
	mutable YScreenPos m_h;
	
	enum class XAnchor { MIDDLE, LEFT, RIGHT } m_xAnchor = XAnchor::MIDDLE, m_screenXAnchor = XAnchor::MIDDLE;
	enum class YAnchor { CENTER, TOP, BOTTOM } m_yAnchor = YAnchor::CENTER, m_screenYAnchor = YAnchor::CENTER;
};

struct ScreenSize {
	XScreenPos width;
	YScreenPos height;
};

template <>
struct fmt::formatter<Dimensions> : fmt::formatter<std::string_view> {
	template <typename FormatContext>
	auto format(Dimensions const& dim, FormatContext& ctx) const {
		std::string_view xAnchor, yAnchor, screenXAnchor, screenYAnchor, sizeMode;
		switch (dim.m_xAnchor) {
		case Dimensions::XAnchor::MIDDLE:
			xAnchor = "MIDDLE";
			break;
		case Dimensions::XAnchor::LEFT:
			xAnchor = "LEFT";
			break;
		case Dimensions::XAnchor::RIGHT:
			xAnchor = "RIGHT";
			break;
		}
		switch (dim.m_screenXAnchor) {
		case Dimensions::XAnchor::MIDDLE:
			screenXAnchor = "MIDDLE";
			break;
		case Dimensions::XAnchor::LEFT:
			screenXAnchor = "LEFT";
			break;
		case Dimensions::XAnchor::RIGHT:
			screenXAnchor = "RIGHT";
			break;
		}
		switch (dim.m_yAnchor) {
		case Dimensions::YAnchor::CENTER:
			yAnchor = "CENTER";
			break;
		case Dimensions::YAnchor::TOP:
			yAnchor = "TOP";
			break;
		case Dimensions::YAnchor::BOTTOM:
			yAnchor = "BOTTOM";
			break;
		}
		switch (dim.m_screenYAnchor) {
		case Dimensions::YAnchor::CENTER:
			screenYAnchor = "CENTER";
			break;
		case Dimensions::YAnchor::TOP:
			screenYAnchor = "TOP";
			break;
		case Dimensions::YAnchor::BOTTOM:
			screenYAnchor = "BOTTOM";
			break;
		}
		switch (dim.m_sizeMode) {
		case Dimensions::SizeMode::NONE:
			sizeMode = "NONE";
			break;
		case Dimensions::SizeMode::EXPLICIT:
			sizeMode = "EXPLICIT";
			break;
		case Dimensions::SizeMode::FIXED_HEIGHT:
			sizeMode = "FIXED_HEIGHT";
			break;
		case Dimensions::SizeMode::FIXED_WIDTH:
			sizeMode = "FIXED_WIDTH";
			break;
		case Dimensions::SizeMode::FIT_INSIDE:
			sizeMode = "FIT_INSIDE";
			break;
		case Dimensions::SizeMode::FIT_OUTSIDE:
			sizeMode = "FIT_OUTSIDE";
			break;
		}
		return fmt::formatter<std::string_view>::format(
			fmt::format(
				"Dimensions:\n"
				"{16}m_x: {0}, m_y: {1}\n"
				"{16}x1: {2}, x2: {3}, xc: {4}\n"
				"{16}y1: {5}, y2: {6}, yc: {7}\n"
				"{16}w: {8}, h: {9}, ar: {10}, SizeMode: {11}\n"
				"{16}XAnchor: {12}, YAnchor: {13}\n"
				"{16}screenXAnchor: {14}, screenYAnchor: {15}",
				dim.m_x,
				dim.m_y,
				dim.x1(),
				dim.x2(),
				dim.xc(),
				dim.y1(),
				dim.y2(),
				dim.yc(),
				dim.w(),
				dim.h(),
				dim.ar(),
				sizeMode,
				xAnchor,
				yAnchor,
				screenXAnchor,
				screenYAnchor,
				SpdLogger::newLineDec
			),
			ctx
		);
	}
};