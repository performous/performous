#include "opengl_text.hh"


#include "fs.hh"
#include "graphic/text_renderer.hh"
#include "graphic/lyrics_color_trans.hh"
#include "graphic/video_driver.hh"
#include "fontconfig/fontconfig.h"
#include "log.hh"
#include "util.hh"
#include "xml.hh"

#include <pango/pangocairo.h>

#include <cstdint>
#include <cmath>
#include <iostream>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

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
	/// Find the first descendant element with the given local tag name (e.g. "text" or "svg:text")
	/// that carries `attrName`, in document (pre-order) traversal order.
	std::optional<std::string> findDescendantAttribute(tinyxml2::XMLElement const& parent, std::string_view localTag, std::string const& attrName) {
		for (auto const& childRef : xml::childElements(parent)) {
			auto const& child = childRef.get();
			if (xml::localName(child) == localTag) {
				if (auto val = xml::findAttribute(child, attrName)) return val;
			}
			if (auto val = findDescendantAttribute(child, localTag, attrName)) return val;
		}
		return std::nullopt;
	}

	void parseTheme(fs::path const& themeFile, TextStyle &_theme, float &_width, float &_height, float &_x, float &_y, SvgTxtTheme::Align& _align) {
		tinyxml2::XMLDocument doc;
		if (xml::loadFile(doc, themeFile.string()) != tinyxml2::XML_SUCCESS)
			throw std::runtime_error("Unable to load text theme " + themeFile.string() + ": " + xml::errorStr(doc));
		auto const svgOpt = xml::rootElement(doc);
		if (!svgOpt || xml::localName(svgOpt->get()) != "svg")
			throw std::runtime_error("Unable to find text theme info width in " + themeFile.string());
		auto const& svg = svgOpt->get();
		// Parse width attribute
		auto const width = xml::findAttribute(svg, "width");
		if (!width) throw std::runtime_error("Unable to find text theme info width in " + themeFile.string());
		_width = sconv<float>(*width);
		// Parse height attribute
		auto const height = xml::findAttribute(svg, "height");
		if (!height) throw std::runtime_error("Unable to find text theme info height in " + themeFile.string());
		_height = sconv<float>(*height);
		// Parse text style attribute (CSS rules)
		auto const style = findDescendantAttribute(svg, "text", "style");
		if (!style) throw std::runtime_error("Unable to find text theme info style in " + themeFile.string());
		std::istringstream iss(*style);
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
				_theme.fontalign = value;
				if (value == "start") _align = SvgTxtTheme::Align::LEFT;
				else if (value == "middle") _align = SvgTxtTheme::Align::CENTER;
				else if (value == "end") _align = SvgTxtTheme::Align::RIGHT;
			}
		}
		// Parse x and y attributes
		auto const x = findDescendantAttribute(svg, "text", "x");
		if (!x) throw std::runtime_error("Unable to find text theme info x in " + themeFile.string());
		_x = sconv<float>(*x);
		auto const y = findDescendantAttribute(svg, "text", "y");
		if (!y) throw std::runtime_error("Unable to find text theme info y in " + themeFile.string());
		_y = sconv<float>(*y);
	}
}

SvgTxtThemeSimple::SvgTxtThemeSimple(fs::path const& themeFile, float factor) : m_factor(factor) {
	SvgTxtTheme::Align a;
	float tmp;
	parseTheme(themeFile, m_text, tmp, tmp, tmp, tmp, a);
}

void SvgTxtThemeSimple::render(std::string const& text) {
	if (!m_opengl_text.get() || m_cache_text != text) {
		m_cache_text = text;

		static TextRenderer renderer;

		m_opengl_text = std::make_unique<OpenGLText>(renderer.render(text, m_text, m_factor));
	}
}

void SvgTxtThemeSimple::draw(Window& window) {
	m_opengl_text->draw(window);
}

SvgTxtTheme::SvgTxtTheme(fs::path const& themeFile, float factor): m_align(), m_factor(factor) {
	parseTheme(themeFile, m_textstyle, m_width, m_height, m_x, m_y, m_align);
	dimensions.middle(-0.5f + m_x / m_width).center((m_y - 0.5f * m_height) / m_width);
}

void SvgTxtTheme::setHighlight(fs::path const& themeFile) {
	float a,b,c,d;
	Align e;
	parseTheme(themeFile, m_textstyle_highlight, a, b, c, d, e);
}

void SvgTxtTheme::draw(Window& window, std::string _text) {
	std::vector<TZoomText> tmp;
	TZoomText t;
	t.string = _text;
	t.factor = 1.0f;
	tmp.push_back(t);
	draw(window, tmp);
}

void SvgTxtTheme::draw(Window& window, std::vector<TZoomText>& _text, bool lyrics) {
	std::string tmp;

	for (auto& zt: _text) {
		tmp += zt.string;
		if (zt.color) tmp += fmt::format("\x1F{},{},{},{}", zt.color->r, zt.color->g, zt.color->b, zt.color->a); // re-render when only the color changes
	}

	if (m_opengl_text.size() != _text.size() || m_cache_text != tmp) {
		m_cache_text = tmp;
		m_opengl_text.clear();
		auto renderer = TextRenderer();
		for (const auto& zt: _text) {
			// A colored piece is rendered with that color as its fill (not tinted, which would multiply by the theme's fill color)
			TextStyle style = m_textstyle;
			if (zt.color) style.fill_col = *zt.color;
			m_opengl_text.emplace_back(std::make_unique<OpenGLText>(renderer.render(zt.string, style, m_factor)));
		}
	}
	float text_x = 0.0f;
	float text_y = 0.0f;
	// First compute maximum height and whole length
	for (size_t i = 0; i < _text.size(); i++ ) {
		text_x += m_opengl_text[i]->getWidth();
		text_y = std::max(text_y, m_opengl_text[i]->getHeight());
	}

	float texture_ar = text_x / text_y;
	m_texture_width = std::min(0.96f, text_x / Constant::targetWidth); // targetWidth is defined in video_driver.cc, it's the base rendering width, used to project the svg onto a gltexture. currently we're targeting 1366x768 as base resolution.
	float position_x = dimensions.x1();

	if (m_align == Align::CENTER) position_x -= 0.5f * m_texture_width;
	if (m_align == Align::RIGHT) position_x -= m_texture_width;

	if ((position_x + m_texture_width > 0.48f)) {
		m_texture_width = (0.48f - position_x) ;
	}
	m_texture_height = m_texture_width / texture_ar; // Keep aspect ratio.
	for (size_t i = 0; i < _text.size(); i++) {
		float syllable_x = m_opengl_text[i]->getWidth();
		float syllable_width = syllable_x *  m_texture_width / text_x * _text[i].factor;
		float syllable_height = m_texture_height * _text[i].factor;
		float syllable_ar = syllable_width / syllable_height;
		Dimensions dim(syllable_ar);
		dim.fixedHeight(m_texture_height).center(dimensions.y1());
		dim.middle(position_x + 0.5f * dim.w());
		TexCoords tex;
		float factor = _text[i].factor;
		if (factor > 1.0f) {
			LyricColorTrans lc(window, m_textstyle.fill_col, m_textstyle.stroke_col, m_textstyle_highlight.fill_col, m_textstyle_highlight.stroke_col);
			dim.fixedWidth(dim.w() * factor);
			m_opengl_text[i]->draw(window, dim, tex);
		}
		else {
			m_opengl_text[i]->draw(window, dim, tex);
		}
		position_x += (syllable_width / factor) * (lyrics ? 1.1f : 1.0f);
	}
}

Size SvgTxtTheme::measure(std::string const& text) {
	auto width = 0.0f;

	for (auto&& t : m_opengl_text)
		width += t->getWidth();
	return TextRenderer().measure(text, m_textstyle, m_factor) / width;
}

