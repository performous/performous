#include "opengl_text.hh"


#include "configuration.hh"
#include "fs.hh"
#include "graphic/text_renderer.hh"
#include "graphic/lyrics_color_trans.hh"
#include "graphic/video_driver.hh"
#include "graphic/window.hh"
#include "fontconfig/fontconfig.h"
#include "libxml++.hh"
#include "log.hh"
#include "screenpos.hh"

#include <pango/pangocairo.h>

#include <cstdint>
#include <cmath>
#include <iostream>
#include <locale>
#include <optional>
#include <sstream>

void loadFonts() {
	auto config = std::unique_ptr<FcConfig, decltype(&FcConfigDestroy)>(FcInitLoadConfig(), &FcConfigDestroy);
	for (fs::path const& font: listFiles("fonts")) {
		FcBool err = FcConfigAppFontAddFile(config.get(), reinterpret_cast<const FcChar8*>(font.string().c_str()));
		SpdLogger::info(LogSystem::TEXT, fmt::runtime("Loading font={} : {})"), font, err == FcTrue ? "OK" : "Error");
	}
	if (!FcConfigBuildFonts(config.get()))
		throw std::runtime_error("Could not build font database.");

		// FcConfigSetCurrent increments the refcount of config, thus the local handle on config can be deleted safely.
	FcConfigSetCurrent(config.get());

	// This would all be very useless if pango+cairo didn't use the fontconfig+freetype backend:

	PangoCairoFontMap *map = PANGO_CAIRO_FONT_MAP(pango_cairo_font_map_get_default());
	SpdLogger::info(LogSystem::TEXT, "PangoCairo using font map={}.", G_OBJECT_TYPE_NAME(map));
	if (pango_cairo_font_map_get_font_type(map) != CAIRO_FONT_TYPE_FT) {
		PangoCairoFontMap *ftMap = PANGO_CAIRO_FONT_MAP(pango_cairo_font_map_new_for_font_type(CAIRO_FONT_TYPE_FT));
		if (ftMap) {
			SpdLogger::info(LogSystem::TEXT, "Switching to font map={}.", G_OBJECT_TYPE_NAME(ftMap));
			pango_cairo_font_map_set_default(ftMap);
		}
		else {
			SpdLogger::error(LogSystem::TEXT, "Can't switch to FreeType; fonts will be unavailable!");
		}
	}
}

OpenGLText::OpenGLText(std::string const& text, std::unique_ptr<Texture>& texture, float width, float height)
: m_text(text), m_texture(std::move(texture)), m_width(width), m_height(height) {
}

OpenGLText::OpenGLText(OpenGLText&& other)
: m_text(std::move(other.m_text)), m_texture(std::move(other.m_texture)), m_width(other.m_width), m_height(other.m_height) {
	other.m_width = other.m_height = 0.f;
}

OpenGLText& OpenGLText::operator=(OpenGLText&& other) {
	m_text = std::move(other.m_text);
	m_texture = std::move(other.m_texture);
	m_width = other.m_width;
	m_height = other.m_height;

	other.m_width = other.m_height = 0.f;

	return *this;
}

void OpenGLText::draw(Window& window) {
	m_texture->draw(window);
}

void OpenGLText::draw(Window& window, Dimensions &_dim, TexCoords &_tex) {
	m_texture->dimensions = _dim;
	m_texture->tex = _tex;
	m_texture->draw(window);
}

namespace {
	void parseTheme(fs::path const& themeFile, TextStyle &_theme, float &_width, float &_height, float &_x, float &_y, TextAlign& _align) {
		xmlpp::Node::PrefixNsMap nsmap;
		nsmap["svg"] = "http://www.w3.org/2000/svg";
		xmlpp::DomParser dom(themeFile.string());
		// Parse width attribute
		auto n = dom.get_document()->get_root_node()->find("/svg:svg/@width",nsmap);
		if (n.empty()) throw std::runtime_error("Unable to find text theme info width in "+themeFile.string());
		xmlpp::Attribute& width = dynamic_cast<xmlpp::Attribute&>(*n[0]);
		_width = sconv<float>(width.get_value());
		// Parse height attribute
		n = dom.get_document()->get_root_node()->find("/svg:svg/@height",nsmap);
		if (n.empty()) throw std::runtime_error("Unable to find text theme info height in "+themeFile.string());
		xmlpp::Attribute& height = dynamic_cast<xmlpp::Attribute&>(*n[0]);
		_height = sconv<float>(height.get_value());
		// Parse text style attribute (CSS rules)
		n = dom.get_document()->get_root_node()->find("/svg:svg//svg:text/@style",nsmap);
		if (n.empty()) throw std::runtime_error("Unable to find text theme info style in "+themeFile.string());
		xmlpp::Attribute& style = dynamic_cast<xmlpp::Attribute&>(*n[0]);
		std::istringstream iss(style.get_value());
		std::string token;
		while (std::getline(iss, token, ';')) {
			std::istringstream iss2(token);
			iss2.imbue(std::locale::classic());  // SVG numbers always use '.' as decimal separator
			std::getline(iss2, token, ':');
			if (token == "font-size") {
				// Parse as int because https://llvm.org/bugs/show_bug.cgi?id=17782
				int value;
				iss2 >> value;
				_theme.fontsize = static_cast<float>(value);
			}
			else if (token == "font-family") std::getline(iss2, _theme.fontfamily);
			else if (token == "font-style") std::getline(iss2, _theme.fontstyle);
			else if (token == "font-weight") std::getline(iss2, _theme.fontweight);
			else if (token == "stroke-width") iss2 >> _theme.stroke_width;
			else if (token == "stroke-opacity") iss2 >> _theme.stroke_col.a;
			else if (token == "stroke-linejoin") iss2 >> _theme.stroke_linejoin;
			else if (token == "stroke-miterlimit") iss2 >> _theme.stroke_miterlimit;
			else if (token == "stroke-linecap") iss2 >> _theme.stroke_linecap;
			else if (token == "fill-opacity") iss2 >> _theme.fill_col.a;
			else if (token == "fill") iss2 >> _theme.fill_col;
			else if (token == "stroke") iss2 >> _theme.stroke_col;
			else if (token == "text-anchor") {
				std::string value;
				std::getline(iss2, value);
				if (value == "start") _align = TextAlign::LEFT;
				else if (value == "middle") _align = TextAlign::MIDDLE;
				else if (value == "end") _align = TextAlign::RIGHT;
				_theme.fontalign = _align;
			}
		}
		// Parse x and y attributes
		n = dom.get_document()->get_root_node()->find("/svg:svg//svg:text/@x",nsmap);
		if (n.empty()) throw std::runtime_error("Unable to find text theme info x in "+themeFile.string());
		xmlpp::Attribute& x = dynamic_cast<xmlpp::Attribute&>(*n[0]);
		_x = sconv<float>(x.get_value());
		n = dom.get_document()->get_root_node()->find("/svg:svg//svg:text/@y",nsmap);
		if (n.empty()) throw std::runtime_error("Unable to find text theme info y in "+themeFile.string());
		xmlpp::Attribute& y = dynamic_cast<xmlpp::Attribute&>(*n[0]);
		_y = sconv<float>(y.get_value());
	}
}

SvgTxtThemeSimple::SvgTxtThemeSimple(fs::path const& themeFile, float factor) : m_factor(factor) {
	TextAlign a = TextAlign::LEFT;
	float tmp;
	parseTheme(themeFile, m_text, tmp, tmp, tmp, tmp, a);
}

void SvgTxtThemeSimple::render(std::string const& text) {
	const float dpiScale = Window::hiDPIScale();
	if (!m_opengl_text.get() || m_cache_text != text || !almostEqual(m_cached_dpiScale, dpiScale)) {
		m_cache_text = text;
		m_cached_dpiScale = dpiScale;

		m_opengl_text = std::make_unique<OpenGLText>(TextRenderer::render(text, m_text, m_factor));
	}
}

void SvgTxtThemeSimple::draw(Window& window) {
	m_opengl_text->draw(window);
}

SvgTxtTheme::SvgTxtTheme(fs::path const& themeFile, float factor)
  : m_align(TextAlign::LEFT)
  , m_cached_align(TextAlign::LEFT)
  , m_factor(factor)
  , m_origPos([&]() -> InitialPosition {
		float svgWidth = 0.0f, svgHeight = 0.0f, svgX = 0.0f, svgY = 0.0f;
		TextAlign align = TextAlign::LEFT;
		parseTheme(themeFile, m_textstyle, svgWidth, svgHeight, svgX, svgY, align);
		return {
			(svgWidth > 0.0f) ? XScreenPos(-0.5f + svgX / svgWidth) : XScreenPos(0.0f),
			(svgHeight > 0.0f) ? YScreenPos(-0.5f + svgY / svgHeight) : YScreenPos(0.0f),
			align
		};
	}())
{
	resetToInitialPosition();
	m_cached_align = m_align;
}

void SvgTxtTheme::resetToInitialPosition() {
	setAlign(m_origPos.alignment);
	switch (m_origPos.alignment) {
		case TextAlign::LEFT:
			dimensions.left(m_origPos.x);
			break;
		case TextAlign::MIDDLE:
			dimensions.middle(m_origPos.x);
			break;
		case TextAlign::RIGHT:
			dimensions.right(m_origPos.x);
			break;
	}
	// SVG <text y> is the first-line alphabetic baseline (needs baseline offset for exact fidelity):
	// bottom() fits single-line closely but grows multi-line upward; top() flows downward but sits
	// ~1 cap-height lower; center() keeps compatibility with existing themes.
	dimensions.center(m_origPos.y);
}

void SvgTxtTheme::setAlign(TextAlign align) {
	m_align = align;
	m_textstyle.fontalign = align;
}

void SvgTxtTheme::setHighlight(fs::path const& themeFile) {
	float a, b, c, d;
	TextAlign align = TextAlign::LEFT;
	parseTheme(themeFile, m_textstyle_highlight, a, b, c, d, align);
	m_textstyle_highlight.fontalign = m_align;
}

void SvgTxtTheme::draw(Window& window, std::string _text) {
	if (_text.empty()) {
		return;
	}
	std::vector<TZoomText> tmp;
	TZoomText t;
	t.string = _text;
	t.factor = 1.0f;
	tmp.push_back(t);
	draw(window, tmp);
}

void SvgTxtTheme::draw(Window& window, std::vector<TZoomText>& _text, bool lyrics) {
	if (_text.empty()) {
		return;
	}

	std::string tmp;
	for (const auto& zt : _text) {
		tmp += zt.string;
		if (zt.color) tmp += fmt::format("\x1F{},{},{},{}", zt.color->r, zt.color->g, zt.color->b, zt.color->a); // re-render when only the color changes
	}

	const float dpiScale = Window::hiDPIScale();
	const bool dpiChanged = !almostEqual(m_cached_dpiScale, dpiScale);
	const bool textChanged = (m_opengl_text.size() != _text.size() || m_cache_text != tmp || m_align != m_cached_align || dpiChanged);
	if (textChanged) {
		m_cache_text = tmp;
		m_cached_align = m_align;
		m_cached_dpiScale = dpiScale;
		m_opengl_text.clear();
		for (const auto& zt : _text) {
			// A colored piece is rendered with that color as its fill (not tinted, which would multiply by the theme's fill color)
			TextStyle style = m_textstyle;
			if (zt.color) style.fill_col = *zt.color;
			m_opengl_text.emplace_back(std::make_unique<OpenGLText>(
				TextRenderer::render(zt.string, style, m_factor)));
		}
	}

	// Whole-line extents in logical pixels (identical for 1-piece or multi-syllable text)
	float totalLogicalWidth = 0.0f;
	float maxLogicalHeight = 0.0f;
	for (const auto& glText : m_opengl_text) {
		totalLogicalWidth += glText->getWidth();
		maxLogicalHeight = std::max(maxLogicalHeight, glText->getHeight());
	}
	if (!(totalLogicalWidth > 0.0f) || !(maxLogicalHeight > 0.0f)) {
		return;
	}

	// Single source of truth for whole-line Dimensions:
	// preserves caller's explicit sizing if set, otherwise auto-fits from logical pixels.
	if (textChanged || !dimensions.hasSize() || dimensions.hasExplicitSize()) {
		dimensions.autoSizeFromPixels(totalLogicalWidth, maxLogicalHeight, 1.0f, 0.0f, XScreenPos(0.96f));
	}

	XScreenPos lineWidth = dimensions.w();
	if (!(lineWidth > 0.0f)) {
		return;
	}

	const float spacing = (lyrics && config["game/Textstyle"].ui() == 1) ? 1.035f : 1.0f;
	const float lastRatio = m_opengl_text.back()->getWidth() / totalLogicalWidth;

	auto calcSpan = [&](XScreenPos w) -> XScreenPos {
		return w * (spacing - lastRatio * (spacing - 1.0f));
	};

	auto calcStartX = [&](XScreenPos span) -> XScreenPos {
		switch (m_align) {
			case TextAlign::LEFT:   return dimensions.x1();
			case TextAlign::MIDDLE: return dimensions.xc() - 0.5f * span;
			case TextAlign::RIGHT:  return dimensions.x2() - span;
		}
		return dimensions.x1();
	};

	XScreenPos totalSpan = calcSpan(lineWidth);
	XScreenPos position_x = calcStartX(totalSpan);

	// Uniform clamp to [-0.48, 0.48] so off-center long lines shrink without distorting AR
	constexpr XScreenPos kLeftLimit(-0.48f);
	constexpr XScreenPos kRightLimit(0.48f);

	XScreenPos availableWidth = totalSpan;
	switch (m_align) {
		case TextAlign::LEFT:
			availableWidth = kRightLimit - position_x;
			break;
		case TextAlign::MIDDLE:
			availableWidth = 2.0f * std::min(kRightLimit - dimensions.xc(), dimensions.xc() - kLeftLimit);
			break;
		case TextAlign::RIGHT:
			availableWidth = dimensions.x2() - kLeftLimit;
			break;
	}
	if (availableWidth > 0.0f && totalSpan > availableWidth) {
		lineWidth *= (availableWidth / totalSpan);
		totalSpan = calcSpan(lineWidth);
		position_x = calcStartX(totalSpan);
	}

	const YScreenPos lineCenterY = dimensions.yc();

	for (size_t i = 0; i < _text.size(); ++i) {
		const float syllableWidth = m_opengl_text[i]->getWidth();
		const float syllableHeight = m_opengl_text[i]->getHeight();
		if (!(syllableWidth > 0.0f) || !(syllableHeight > 0.0f)) {
			continue;
		}

		const float syllableAR = syllableWidth / syllableHeight;
		const XScreenPos baseWidth = lineWidth * (syllableWidth / totalLogicalWidth);
		const float factor = _text[i].factor;

		Dimensions dim(syllableAR);

		dim.fixedWidth(baseWidth * factor)
			.middle(position_x + 0.5f * baseWidth)
			.center(lineCenterY);

		std::optional<LyricColorTrans> lc;
		if (factor > 1.0f) {
			lc.emplace(window,
				m_textstyle.fill_col, m_textstyle.stroke_col,
				m_textstyle_highlight.fill_col, m_textstyle_highlight.stroke_col);
		}

		TexCoords tex;
		m_opengl_text[i]->draw(window, dim, tex);

		position_x += baseWidth * spacing;
	}
}

ScreenSize SvgTxtTheme::measure(std::string const& text, bool updateDimensions) {
	float logicalW = 0.0f;
	float logicalH = 0.0f;

	if (text == m_cache_text && !m_opengl_text.empty()) {
		// OpenGLText stores logical pixels (pangoSize / pangoBaseScale)
		for (auto const& t : m_opengl_text) {
			logicalW += t->getWidth();
			logicalH = std::max(logicalH, t->getHeight());
		}
	} else {
		const Size pango = TextRenderer::measure(text, m_textstyle);
		logicalW = pango.width / TextRenderer::pangoBaseScale;
		logicalH = pango.height / TextRenderer::pangoBaseScale;
	}

	if (updateDimensions) {
		dimensions.autoSizeFromPixels(logicalW, logicalH, 1.0f, 0.0f, XScreenPos(0.96f));
		return { dimensions.w(), dimensions.h() };
	}

	Dimensions tmp = dimensions;
	tmp.autoSizeFromPixels(logicalW, logicalH, 1.0f, 0.0f, XScreenPos(0.96f));
	return { tmp.w(), tmp.h() };
}
