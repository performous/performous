#pragma once

#include "../log.hh"
#include "screenpos.hh"

#include <cairo.h>
#include <fmt/format.h>

#include <string>


/// class for geometry stuff
class Dimensions {
	enum class InitStates { NONE, AR, HEIGHTWIDTH, ALL };

  public:
	/** Initialize with aspect ratio but no size, centered at screen center. **/
	Dimensions(float ar_ = 0.0f): m_ar(ar_), m_x(), m_w(-1337.0f), m_y(), m_h(-1337.0f), m_xAnchor(), m_screenXAnchor(), m_yAnchor(), m_screenYAnchor()  {}
	/** Initialize with top-left corner and width & height **/
	Dimensions(XScreenPos x1, YScreenPos y1, XScreenPos w, YScreenPos h): m_ar(), m_x(x1), m_w(w), m_y(y1), m_h(h), m_xAnchor(XAnchor::LEFT), m_screenXAnchor(), m_yAnchor(YAnchor::TOP), m_screenYAnchor() {
		m_ar = m_w.adjustedValue() / m_h.adjustedValue();
		SpdLogger::notice(LogSystem::IMAGE, "initialized dimensions from: x1: {}, y1: {}, w: {}, h: {}... ar is: {}", x1, y1, w, h, m_ar);
	}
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
	friend struct fmt::formatter<class Dimensions>;

	XScreenPos screenX() const;
	YScreenPos screenY() const;
  private:
	float m_ar = 0.0f;
	float adjustedAR() const;
	XScreenPos m_x, m_w;
	YScreenPos m_y, m_h;
	enum class XAnchor { MIDDLE, LEFT, RIGHT } m_xAnchor, m_screenXAnchor;
	enum class YAnchor { CENTER, TOP, BOTTOM } m_yAnchor, m_screenYAnchor;
	InitStates initialized() const;
};

template <>
struct fmt::formatter<class Dimensions> : fmt::formatter<std::string> {
	auto format(Dimensions dim, format_context &ctx) const -> decltype(ctx.out()) {
		std::string xAnchor, yAnchor, screenXAnchor, screenYAnchor;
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
		return format_to(ctx.out(),
			"Dimensions:\n"
			"{15}m_x: {0}, m_y: {1}\n"
			"{15}x1: {2}, x2: {3}, xc: {4}\n"
			"{15}y1: {5}, y2: {6}, yc: {7}\n"
			"{15}w: {8}, h: {9}, ar: {10}\n"
			"{15}XAnchor: {11}, YAnchor: {12}\n"
			"{15}screenXAnchor: {13}, screenYAnchor: {14}",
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
			xAnchor,
			yAnchor,
			screenXAnchor,
			screenYAnchor,
			SpdLogger::newLineDec
		);
	}
};
