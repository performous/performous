#include "text_renderer.hh"

#include <algorithm>
#include <memory>
#include <string_view>

namespace {
	PangoAlignment parseAlignment(std::string const& fontalign) {
		if (fontalign == "start") return PANGO_ALIGN_LEFT;
		if (fontalign == "center" || fontalign == "middle") return PANGO_ALIGN_CENTER;
		if (fontalign == "end") return PANGO_ALIGN_RIGHT;
		throw std::logic_error("Unknown font alignment '" + fontalign + "'");
	}

	PangoWeight parseWeight(std::string const& fontweight) {
		if (fontweight == "normal") return PANGO_WEIGHT_NORMAL;
		if (fontweight == "bold") return PANGO_WEIGHT_BOLD;
		if (fontweight == "bolder") return PANGO_WEIGHT_ULTRABOLD;
		throw std::logic_error("Unknown font weight '" + fontweight + "'");
	}

	PangoStyle parseStyle(std::string const& fontstyle) {
		if (fontstyle == "normal") return PANGO_STYLE_NORMAL;
		if (fontstyle == "italic") return PANGO_STYLE_ITALIC;
		if (fontstyle == "oblique") return PANGO_STYLE_OBLIQUE;
		throw std::logic_error("Unknown font style '" + fontstyle + "'");
	}

	float measureLayoutWidth(PangoLayout* layout, std::string_view sv) {
		pango_layout_set_text(layout, sv.data(), static_cast<int>(sv.size()));
		PangoRectangle rec;
		pango_layout_get_pixel_extents(layout, nullptr, &rec);
		return static_cast<float>(rec.width);
	}
}

namespace TextRenderer {
	/**
		* \details   Given a block of text, which possibly contains newlines, and _some_ tab-separated columns,
		*            measure the width of each column in pixels.  Iterate over each line, determining the
		*            width of each column, and keep track of the maximum width seen for each column.  
		*
		* \note      Since typically we have a mix of single items lines and multi-item lines, we only 
		*            consider lines with tab-delimiters for measuring column widths.
		*
		* \param layout  A PangoLayout owned by PreparedLayout.
		* \param text    The text to measure
		* \param         columnWidths An array, into which we pack the maximum column widths
		*
		* \returns       The maximum number of columns over every line
		*/
	size_t measureColumns(PangoLayout* layout, std::string_view text, std::array<float, MAX_COLUMNS>& columnWidths) {
		columnWidths.fill(0.0f);
		size_t maxCols = 0;

		size_t lineStart = 0;
		while (lineStart < text.size()) {
			const size_t lineEnd = text.find('\n', lineStart);
			const std::string_view line = (lineEnd == std::string_view::npos)
				? text.substr(lineStart)
				: text.substr(lineStart, lineEnd - lineStart);

			if (line.find('\t') != std::string_view::npos) {
				size_t colStart = 0;
				size_t colIdx = 0;
            // Skip the line's last column: nothing follows it to push along, so a long last cell
            // (e.g. "just now" where other lines have more date columns) must not widen the column for every line
				while (colIdx+1 < MAX_COLUMNS) {
					const size_t tabPos = line.find('\t', colStart);
					const std::string_view cell = (tabPos == std::string_view::npos)
						? line.substr(colStart)
						: line.substr(colStart, tabPos - colStart);

					columnWidths[colIdx] = std::max(columnWidths[colIdx], measureLayoutWidth(layout, cell));
					++colIdx;

					if (tabPos == std::string_view::npos) {
						break;
					}
					colStart = tabPos + 1;
				}
				maxCols = std::max(maxCols, colIdx);
			}

			if (lineEnd == std::string_view::npos) {
				break;
			}
			lineStart = lineEnd + 1;
		}

		return maxCols;
	}

	Size measure(std::string const& text, TextStyle const& style) {
		return prepareLayout(text, style, 1.0f).pangoSize;
	}

	OpenGLText render(std::string const& text, TextStyle const& style, float m_LOD) {
		const float cairoScale = Window::hiDPIScale() * m_LOD;

		auto prepared = prepareLayout(text, style, cairoScale);
		const int surfaceW = std::max(1, static_cast<int>(std::ceil(prepared.pangoSize.width * cairoScale)));
		const int surfaceH = std::max(1, static_cast<int>(std::ceil(prepared.pangoSize.height * cairoScale)));

		std::shared_ptr<cairo_surface_t> surface(
			cairo_image_surface_create(CAIRO_FORMAT_ARGB32, surfaceW, surfaceH),
			cairo_surface_destroy
		);
		cairo_surface_set_device_scale(surface.get(), cairoScale, cairoScale);

		std::shared_ptr<cairo_t> dc(
			cairo_create(surface.get()),
			cairo_destroy
		);

		// Keep things sharp and fast, we scale with OpenGL anyway...
		cairo_set_antialias(dc.get(), CAIRO_ANTIALIAS_FAST);
		cairo_push_group_with_content(dc.get(), CAIRO_CONTENT_COLOR_ALPHA);
		cairo_set_operator(dc.get(), CAIRO_OPERATOR_SOURCE);

		// Offset matches the 2 * border padding in prepareLayout
		cairo_move_to(dc.get(), style.stroke_width, style.stroke_width);
		pango_cairo_update_layout(dc.get(), prepared.layout.get());
		pango_cairo_layout_path(dc.get(), prepared.layout.get());

		// Render text
		if (style.fill_col.a > 0.0f) {
			cairo_set_source_rgba(dc.get(), style.fill_col.r, style.fill_col.g, style.fill_col.b, style.fill_col.a);
			cairo_fill_preserve(dc.get());
		}
		// Render text border
		if (style.stroke_col.a > 0.0f) {
		// Use proper line-joins and caps.
			cairo_set_line_join(dc.get(), style.LineJoin());
			cairo_set_line_cap(dc.get(), style.LineCap());
			cairo_set_miter_limit(dc.get(), style.stroke_miterlimit);
			cairo_set_line_width(dc.get(), style.stroke_width);
			cairo_set_source_rgba(dc.get(), style.stroke_col.r, style.stroke_col.g, style.stroke_col.b, style.stroke_col.a);
			cairo_stroke(dc.get());
		}
		cairo_pop_group_to_source(dc.get());
		cairo_set_operator(dc.get(), CAIRO_OPERATOR_OVER);
		cairo_paint(dc.get());

		// Load into OpenGL texture

		Bitmap bitmap(cairo_image_surface_get_data(surface.get()));
		bitmap.fmt = pix::Format::INT_ARGB;
		bitmap.linearPremul = true;
		bitmap.renderScale = cairoScale * pangoBaseScale;
		bitmap.resize(static_cast<unsigned>(surfaceW), static_cast<unsigned>(surfaceH));

		auto texture = std::make_unique<Texture>();
		texture->load(bitmap); // Sets texture->dimensions via autoSizeFromPixels

		// Store logical dimensions (or pangoSize) rather than raw Cairo canvas pixels
		return OpenGLText(text, texture, prepared.pangoSize.width / pangoBaseScale, prepared.pangoSize.height / pangoBaseScale);
	}

	PreparedLayout prepareLayout(std::string const& text, TextStyle const& style, float cairoScale) {
		std::shared_ptr<cairo_surface_t> surface(
			cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1),
			cairo_surface_destroy
		);
		cairo_surface_set_device_scale(surface.get(), cairoScale, cairoScale);

		std::shared_ptr<cairo_t> dc(
			cairo_create(surface.get()),
			cairo_destroy
		);

		std::shared_ptr<PangoLayout> layout(
			pango_cairo_create_layout(dc.get()),
			g_object_unref
		);

		std::shared_ptr<PangoFontDescription> desc(pango_font_description_new(), pango_font_description_free);
		pango_font_description_set_weight(desc.get(), parseWeight(style.fontweight));
		pango_font_description_set_style(desc.get(), parseStyle(style.fontstyle));
		pango_font_description_set_family(desc.get(), style.fontfamily.c_str());
		pango_font_description_set_absolute_size(desc.get(), style.fontsize * PANGO_SCALE);

		pango_layout_set_alignment(layout.get(), parseAlignment(style.fontalign));
		pango_layout_set_font_description(layout.get(), desc.get());
		pango_cairo_update_layout(dc.get(), layout.get());

		// IFF the text has columns (like the historical hiscores table) nicely format the columns
		if (text.find('\t') != std::string::npos) {
			std::array<float, MAX_COLUMNS> colWidths{};
			const size_t maxCols = measureColumns(layout.get(), text, colWidths);
			if (maxCols > 1) {
				const size_t numTabs = maxCols - 1;
				const float spacer = measureLayoutWidth(layout.get(), "WWWW");
				PangoTabArray* tabArray = pango_tab_array_new(static_cast<int>(numTabs), TRUE);
				float position = 0.0f;
				for (size_t i = 0; i < numTabs; ++i) {
					position += colWidths[i] + spacer;
					pango_tab_array_set_tab(tabArray, static_cast<int>(i), PANGO_TAB_LEFT, static_cast<int>(std::lround(position)));
				}
				pango_layout_set_tabs(layout.get(), tabArray);
				pango_tab_array_free(tabArray);
			}
		}

		pango_layout_set_text(layout.get(), text.c_str(), -1);

		PangoRectangle rec;
		pango_layout_get_pixel_extents(layout.get(), nullptr, &rec);

		// Keep padding identical between measure and render
		const float border = style.stroke_width;
		const Size pangoSize{
			std::ceil(static_cast<float>(rec.width) + border * 2.0f),
			std::ceil(static_cast<float>(rec.height) + border * 2.0f)
		};

		return { std::move(surface), std::move(dc), std::move(layout), pangoSize };
	}

}
