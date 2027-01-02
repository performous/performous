#pragma once

#include "opengl_text.hh"
#include "size.hh"

#include <pango/pangocairo.h>

#include <string>
#include <array>

namespace TextRenderer {
	const size_t MAX_COLUMNS{32};  // The maximum number of lines/columns we will measure
	constexpr float pangoBaseScale = 2.0f;

	struct PreparedLayout {
		std::shared_ptr<cairo_surface_t> surface;
		std::shared_ptr<cairo_t> dc;
		std::shared_ptr<PangoLayout> layout;
		Size pangoSize; // Raw Pango extents + stroke padding
	};
	PreparedLayout prepareLayout(std::string const& text, TextStyle const& style, float cairoScale);
	OpenGLText render(const std::string &, const TextStyle&, float m_LOD);
	Size measure(const std::string &, const TextStyle&);
	size_t measureColumns(PangoLayout* layout, std::string_view text, std::array<float, MAX_COLUMNS>& columnWidths);
};

