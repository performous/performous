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

Dimensions& Dimensions::autoSizeFromPixels(float pxWidth, float pxHeight, float renderScale, float arOverride, XScreenPos maxWidth) {
	if (!(pxWidth > 0.0f) || !(pxHeight > 0.0f) || !(renderScale > 0.0f) || !(maxWidth > 0.0f)) {
		SpdLogger::error(LogSystem::IMAGE, "Dimensions::autoSizeFromPixels invalid parameters. pxWidth={:.5f}, pxHeight={:.5f}, renderScale={:.5f}", pxWidth, pxHeight, renderScale);
		return *this;
	}

	const float intrinsicAR = !almostEqual(arOverride, 0.0f) ? arOverride : (pxWidth / pxHeight);

	if (hasExplicitSize()) {
		return ar(intrinsicAR);
	}

	m_autoLogicalWidth = pxWidth / renderScale;
	m_autoMaxWidth = maxWidth;
	m_ar = intrinsicAR;
	m_sizeMode = SizeMode::FIT_INSIDE;
	m_reqH = YScreenPos(1.0f);
	m_isAutoSize = true;
	m_cachedVirtH = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	resolveSize();
	return *this;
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

float Dimensions::adjustedAR() const {
	return m_ar * Window::virtH();
}

Dimensions& Dimensions::fixedWidth(XScreenPos w) {
	m_sizeMode = SizeMode::FIXED_WIDTH;
	m_reqW = w;
	m_w = w; // Immediately visible even if m_ar or Window::virtH() is not set yet
	m_cachedVirtH = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	m_autoLogicalWidth = 0.0f;
	m_isAutoSize = false;
	resolveSize();
	return *this;
}

Dimensions& Dimensions::fixedHeight(YScreenPos h) {
	m_sizeMode = SizeMode::FIXED_HEIGHT;
	m_reqH = h;
	m_h = h;
	m_cachedVirtH = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	m_autoLogicalWidth = 0.0f;
	m_isAutoSize = false;	
	resolveSize();
	return *this;
}

Dimensions& Dimensions::stretch(XScreenPos w, YScreenPos h) {
	if (w < 0.0f || h < 0.0f) {
		SpdLogger::error(LogSystem::IMAGE, "Dimensions::stretch() invalid size, w={}, h={}.", w, h);
		return *this;
	}
	m_sizeMode = SizeMode::EXPLICIT;
	m_isAutoSize = false;
	m_autoLogicalWidth = 0.0f;
	m_ar = 0.0f;
	m_w = w;
	m_h = h;
	m_cachedVirtH = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	return *this;
}

Dimensions& Dimensions::ar(float ar_) {
	m_ar = ar_;
	if (m_sizeMode == SizeMode::NONE || m_sizeMode == SizeMode::EXPLICIT) {
		return *this;
	}
	// Preserve FIXED_WIDTH / FIXED_HEIGHT / FIT_INSIDE / FIT_OUTSIDE on async texture loads
	m_cachedVirtH = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	resolveSize();
	return *this;
}

float Dimensions::ar() const {
	if (m_sizeMode == SizeMode::EXPLICIT) {
		const float adjH = m_h.adjustedValue();
		return (m_w > 0.0f && adjH > 0.0f) ? (m_w.adjustedValue() / adjH) : 0.0f;
	}
	return m_ar;
}

Dimensions& Dimensions::autoFit(float ar_, XScreenPos w, YScreenPos h) {
	m_ar = ar_;
	m_autoLogicalWidth = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	fitInternal(w, h, false);
	m_isAutoSize = true;
	return *this;
}

Dimensions& Dimensions::fitInternal(XScreenPos newW, YScreenPos newH, bool outside) {
	if (!(newW > 0.0f) || !(newH > 0.0f)) {
		SpdLogger::error(LogSystem::IMAGE, "Dimensions::fitInternal(): invalid container dimensions w={}, h={}", newW, newH);
		return *this;
	}

	if (m_sizeMode == SizeMode::EXPLICIT && m_w > 0.0f && m_h > 0.0f) {
		// Pure screen-fraction box (no intrinsic AR): scale uniformly in raw space
		XScreenPos containerWidth = newW;
		YScreenPos containerHeight = newH;
		if (!outside && (newW > 1.0f || newH > 1.0f)) {
			const float containerScale = std::fmin(XScreenPos(1.0f) / newW, YScreenPos(1.0f) / newH);
			containerWidth *= containerScale;
			containerHeight *= containerScale;
		}
		const float xRatio = containerWidth / m_w;
		const float yRatio = containerHeight / m_h;
		const float factor = outside ? std::fmax(xRatio, yRatio) : std::fmin(xRatio, yRatio);
		m_w *= factor;
		m_h *= factor;
		return *this;
	}

	// Works even if m_ar is not set yet: resolves automatically once ar() is provided
	m_sizeMode = outside ? SizeMode::FIT_OUTSIDE : SizeMode::FIT_INSIDE;
	m_reqW = newW;
	m_reqH = newH;
	m_cachedVirtH = 0.0f;
	m_cachedLogicalWidth = 0.0f;
	m_autoLogicalWidth = 0.0f;
	m_isAutoSize = false;
	resolveSize();
	return *this;
}

void Dimensions::computeFit(XScreenPos reqW, YScreenPos reqH, bool outside, float virtH) const {
	XScreenPos containerWidth = reqW;
	YScreenPos containerHeight = reqH;
	if (!outside && (reqW > 1.0f || reqH > 1.0f)) {
		const float containerScale = std::fmin(XScreenPos(1.0f) / reqW, YScreenPos(1.0f) / reqH);
		containerWidth *= containerScale;
		containerHeight *= containerScale;
	}

	// Raw width/height ratio that yields visual aspect ratio m_ar under virtH
	const XScreenPos baseW(m_ar * virtH);
	const YScreenPos baseH(1.0f);
	const float xRatio = containerWidth / baseW;
	const float yRatio = containerHeight / baseH;
	const float factor = outside ? std::fmax(xRatio, yRatio) : std::fmin(xRatio, yRatio);

	m_w = baseW * factor;
	m_h = baseH * factor;
}

void Dimensions::resolveSize() const {
	if (m_sizeMode == SizeMode::NONE || m_sizeMode == SizeMode::EXPLICIT) {
		return;
	}
	const float virtH = Window::virtH();
	if (!(virtH > 0.0f) || !(m_ar > 0.0f)) {
		return;
	}
	if (m_isAutoSize && m_autoLogicalWidth > 0.0f) {
		const float logicalWidth = Window::logicalW();
		if (!(logicalWidth > 0.0f)) {
			return;
		}
		if (m_cachedVirtH == virtH && m_cachedLogicalWidth == logicalWidth) {
			return;
		}
		const XScreenPos naturalWidth(std::min(m_autoMaxWidth.rawValue(), m_autoLogicalWidth / logicalWidth));
		computeFit(naturalWidth, m_reqH, false, virtH);
		m_cachedVirtH = virtH;
		m_cachedLogicalWidth = logicalWidth;
		return;
	}
	// Exact comparison: Window::virtH() is identical every frame until an actual resize
	if (m_cachedVirtH == virtH) {
		return;
	}

	switch (m_sizeMode) {
		case SizeMode::FIXED_WIDTH:
			m_w = m_reqW;
			m_h = YScreenPos(m_reqW / (m_ar * virtH));
			break;
		case SizeMode::FIXED_HEIGHT:
			m_h = m_reqH;
			m_w = XScreenPos(m_reqH * m_ar * virtH);
			break;
		case SizeMode::FIT_INSIDE:
			computeFit(m_reqW, m_reqH, false, virtH);
			break;
		case SizeMode::FIT_OUTSIDE:
			computeFit(m_reqW, m_reqH, true, virtH);
			break;
		case SizeMode::NONE:
			[[fallthrough]];
		case SizeMode::EXPLICIT:
			break;
	}
	m_cachedVirtH = virtH;
}

Dimensions& Dimensions::fitInside(XScreenPos w, YScreenPos h) {
	return fitInternal(w, h, false);
}

Dimensions& Dimensions::fitOutside(XScreenPos w, YScreenPos h) {
	return fitInternal(w, h, true);
}

Dimensions& Dimensions::move(XScreenPos x, YScreenPos y) {
	m_x += x;
	m_y += y;
	return *this;
}

XScreenPos Dimensions::x1() const {
	switch (m_xAnchor) {
	  case XAnchor::LEFT: return screenX() + m_x;
	  case XAnchor::MIDDLE: return screenX() + m_x - 0.5f * w();
	  case XAnchor::RIGHT: return screenX() + m_x - w();
	}
	throw std::logic_error("Unknown value in Dimensions::m_xAnchor");
}

YScreenPos Dimensions::y1() const {
	switch (m_yAnchor) {
	  case YAnchor::TOP: return screenY() + m_y;
	  case YAnchor::CENTER: return screenY() + m_y - 0.5f * h();
	  case YAnchor::BOTTOM: return screenY() + m_y - h();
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
	resolveSize();
	return m_w;
}

YScreenPos Dimensions::h() const {
	resolveSize();
	return m_h;
}