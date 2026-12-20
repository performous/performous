#include "dimensions.hh"

#include "../log.hh"
#include "window.hh"

#include <cmath>
#include <stdexcept>

XScreenPos Dimensions::screenX() const {
	switch (m_screenXAnchor) {
	  case XAnchor::MIDDLE: return XScreenPos(0.0f);
	  case XAnchor::LEFT: return XScreenPos(-0.5f);
	  case XAnchor::RIGHT: return XScreenPos(0.5f);
	}
	throw std::logic_error("Dimensions::screenX(): unknown m_screenXAnchor value");
}

YScreenPos Dimensions::screenY() const {
	switch (m_screenYAnchor) {
	  case YAnchor::CENTER: return YScreenPos(0.0f);
	  case YAnchor::TOP: return YScreenPos(-0.5f);
	  case YAnchor::BOTTOM: return YScreenPos(0.5f);
	}
	throw std::logic_error("Dimensions::screenY(): unknown m_screenYAnchor value");
}

Dimensions::InitStates Dimensions::initialized() const {
	bool _ar = !almostEqual(m_ar, 0.0f) && !std::isnan(m_ar);
	bool _w = (m_w > 0.0f) && !isnan(m_w);
	bool _h = (m_h > 0.0f) && !isnan(m_h);
	SpdLogger::notice(LogSystem::IMAGE, "Dimensions::initialized(): ar={:.4f}, width={}, height={}, _ar={}, _w={}, _h={}", m_ar, m_w, m_h, _ar, _w, _h);
	if (_ar && _w && _h) return InitStates::ALL;
	if (_w && _h) return InitStates::HEIGHTWIDTH;
	if (_ar) return InitStates::AR;
	return InitStates::NONE;
}

Dimensions& Dimensions::middle(XScreenPos x, bool keepAnchor) {
	m_x = x;
	if (!keepAnchor) m_screenXAnchor = XAnchor::MIDDLE;
	m_xAnchor = XAnchor::MIDDLE;
	return *this;
}
Dimensions& Dimensions::left(XScreenPos x, bool keepAnchor) {
	m_x = x;
	if (!keepAnchor) m_screenXAnchor = XAnchor::MIDDLE;
	m_xAnchor = XAnchor::LEFT;
	return *this;
}
Dimensions& Dimensions::right(XScreenPos x, bool keepAnchor) {
	m_x = x;
	if (!keepAnchor) m_screenXAnchor = XAnchor::MIDDLE;
	m_xAnchor = XAnchor::RIGHT;
	return *this;
}
Dimensions& Dimensions::screenMiddle(XScreenPos x) {
	m_screenXAnchor = XAnchor::MIDDLE;
	middle(x, true);
	return *this;
}
Dimensions& Dimensions::screenLeft(XScreenPos x) {
	m_screenXAnchor = XAnchor::LEFT;
	left(x, true);
	return *this;
}
Dimensions& Dimensions::screenRight(XScreenPos x) {
	m_screenXAnchor = XAnchor::RIGHT;
	right(x, true);
	return *this;
}
Dimensions& Dimensions::center(YScreenPos y, bool keepAnchor) {
	m_y = y;
	if (!keepAnchor) m_screenYAnchor = YAnchor::CENTER;
	m_yAnchor = YAnchor::CENTER;
	return *this;
}
Dimensions& Dimensions::top(YScreenPos y, bool keepAnchor) {
	m_y = y;
	if (!keepAnchor) m_screenYAnchor = YAnchor::CENTER;
	m_yAnchor = YAnchor::TOP;
	return *this;
}
Dimensions& Dimensions::bottom(YScreenPos y, bool keepAnchor) {
	m_y = y;
	if (!keepAnchor) m_screenYAnchor = YAnchor::CENTER;	
	m_yAnchor = YAnchor::BOTTOM;
	return *this;
}
Dimensions& Dimensions::screenCenter(YScreenPos y) {
	m_screenYAnchor = YAnchor::CENTER;
	center(y, true);
	return *this;
}
Dimensions& Dimensions::screenTop(YScreenPos y) {
	m_screenYAnchor = YAnchor::TOP;
	top(y, true);
	return *this;
}
Dimensions& Dimensions::screenBottom(YScreenPos y) {
	m_screenYAnchor = YAnchor::BOTTOM;
	bottom(y, true);
	return *this;
}
Dimensions& Dimensions::ar(float ar) {
	m_ar = ar;
	return fixedWidth(m_w);
}

float Dimensions::adjustedAR() const {
	return m_ar * Window::virtH();
}

Dimensions& Dimensions::fixedWidth(XScreenPos w) {
	auto _init = initialized();
	if (_init != InitStates::ALL && _init != InitStates::AR) return *this; // no-op if Dimensions not actually initialized.
		SpdLogger::notice(LogSystem::IMAGE, "fixedWidth() before, w={}, Dimensions={}", w, *this);
	m_w = w;
	m_h = YScreenPos(w / adjustedAR());
	SpdLogger::notice(LogSystem::IMAGE, "fixedWidth() after, w={}, Dimensions={}", w, *this);
	return *this;
}

Dimensions& Dimensions::fitInside(XScreenPos w, YScreenPos h) {
	return fitInternal(w, h, false);
}
/// fits outside
Dimensions& Dimensions::fitOutside(XScreenPos w, YScreenPos h) {
	return fitInternal(w, h, true);
}

Dimensions& Dimensions::fixedHeight(YScreenPos h) {
	auto _init = initialized();
	if (_init != InitStates::ALL && _init != InitStates::AR) return *this; // no-op if Dimensions not actually initialized.
	SpdLogger::notice(LogSystem::IMAGE, "fixedHeight() before, h={}, Dimensions={}", h, *this);
	m_w = XScreenPos(h * adjustedAR());
	m_h = h;
	SpdLogger::notice(LogSystem::IMAGE, "fixedHeight() after, h={}, Dimensions={}", h, *this);
	return *this;
}
	
Dimensions& Dimensions::move(XScreenPos x, YScreenPos y) {
	m_x += x;
	m_y += y;
	return *this;
}
	float Dimensions::ar() const {
	return m_ar;
}
XScreenPos Dimensions::x1() const {
	switch (m_xAnchor) {
	  case XAnchor::LEFT: return screenX() + m_x;
	  case XAnchor::MIDDLE: return screenX() + m_x - 0.5f * m_w;
	  case XAnchor::RIGHT: return screenX() + m_x - m_w;
	}
	throw std::logic_error("Unknown value in Dimensions::m_xAnchor");
	}
YScreenPos Dimensions::y1() const {
	switch (m_yAnchor) {
	  case YAnchor::TOP: return screenY() + m_y;
	  case YAnchor::CENTER: return screenY() + m_y - 0.5f * m_h;
	  case YAnchor::BOTTOM: return screenY() + m_y - m_h;
	}
	throw std::logic_error("Unknown value in Dimensions::m_yAnchor");
	}
XScreenPos Dimensions::x2() const {
	return x1() + w();
}
YScreenPos Dimensions::y2() const {
	return y1() + h();
}
XScreenPos Dimensions::xc() const {
	return x1() + 0.5f * w();
}
YScreenPos Dimensions::yc() const {
	return y1() + 0.5f * h();
}
XScreenPos Dimensions::w() const {
	return m_w;
}
YScreenPos Dimensions::h() const {
	return m_h;
}

Dimensions& Dimensions::stretch(XScreenPos w, YScreenPos h) {
	if (w < 0.0f || h < 0.0f) {
		SpdLogger::error(LogSystem::IMAGE, "Dimensions::stretch() invalid size, w={}, h={}.", w, h);
		return *this;
	}
	std::string logMsg{"Dimensions::stretch(XScreenPos, YScreenPos)..."};
	fmt::format_to(std::back_inserter(logMsg), " w: {}, h: {}, ar: {}", m_w, m_h, ar());
	m_w = w;
	m_h = h;
	m_ar = w.adjustedValue() / h.adjustedValue();
	fmt::format_to(std::back_inserter(logMsg), ", new w: {}, new h: {}, new ar: {}", m_w, m_h, ar());
	SpdLogger::notice(LogSystem::IMAGE, "{}", logMsg);
	return *this;
}

Dimensions& Dimensions::fitInternal(XScreenPos w, YScreenPos h, bool outside) {
	if (initialized() == InitStates::NONE) {
		return *this; // No-op if uninitialized.
	}
	if (!(w > 0.0f) || !(h > 0.0f)) { // Rejects <= 0 and NaN
		SpdLogger::error(LogSystem::IMAGE, "fitInternal(): invalid container dimensions w={}, h={}", w, h);
		return *this;
	}
	XScreenPos containerWidth = w;
	YScreenPos containerHeight = h;
	if (w > 1.0f || h > 1.0f) {
		const float containerScale = std::fmin(XScreenPos(1.0f) / w, YScreenPos(1.0f) / h);
		containerWidth *= containerScale;
		containerHeight *= containerScale;
	}
	float xRatio = 1.0f;
	float yRatio = 1.0f;
	std::string logMsg{"fitInternal() "};
	switch (initialized()) {
		case InitStates::ALL: [[fallthrough]];
		case InitStates::HEIGHTWIDTH:
			logMsg += ", initialized state: HEIGHTWIDTH";
			xRatio = containerWidth / m_w;
			yRatio = containerHeight / m_h;
			break;
		case InitStates::AR: // Use dummy height and width, we only care about AR.
			logMsg += ", initialized state: AR";
			// Translate pixel AR into raw screen-fraction proportions so that
			// adjustedValue() at draw time reproduces m_ar exactly.
			m_w = XScreenPos(adjustedAR());
			m_h = YScreenPos(1.0f);
			xRatio = containerWidth / m_w;
			yRatio = containerHeight / m_h;
	}
	fmt::format_to(std::back_inserter(logMsg), ", m_w={}, m_h={}", m_w, m_h);
	const float factor = outside ? std::fmax(xRatio, yRatio) : std::fmin(xRatio, yRatio);
	m_w *= factor;
	m_h *= factor;
	fmt::format_to(std::back_inserter(logMsg), ", containerWidth={}, containerHeight={}, xRatio={:.4f}, yRatio={:.4f}, factor={:.4f}, *this={}", containerWidth, containerHeight, xRatio, yRatio, factor, *this);
	SpdLogger::notice(LogSystem::IMAGE, "{}", logMsg);
	return *this;
}
