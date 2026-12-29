#pragma once

#include "graphic/glmath.hh"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

/// A decoded picture of a video: planar YUV with 8 bits per sample. It contains no ffmpeg or OpenGL.
struct VideoFrame {
	/// One of the Y, U and V planes. U and V are often smaller than Y.
	struct Plane {
		std::uint8_t const* data = nullptr;  ///< Top row first
		int stride = 0;  ///< Bytes from one row to the next, at least width
		int width = 0;
		int height = 0;
	};
	std::array<Plane, 3> planes;
	double timestamp = 0.0;  ///< Position in the video, in seconds
	bool fullRange = false;  ///< Do samples use all of 0-255 (as in JPEG), instead of 16-235 for Y and 16-240 for U and V?
	std::size_t bytes = 0;  ///< Memory used
	std::shared_ptr<void const> buffer;  ///< Keeps the data of the planes in memory

	bool empty() const { return !buffer; }  ///< Marks the end of the video
	int width() const { return planes[0].width; }
	int height() const { return planes[0].height; }
};

/// Matrix from (Y, U, V, 1), each 0-1 as OpenGL reads them from a texture, to sRGB (before clamping).
/// Like swscale unless told otherwise, it always assumes BT.601 colours.
inline glmath::mat4 yuvToRgb(bool fullRange) {
	float const kr = 0.299f, kb = 0.114f, kg = 1.0f - kr - kb;
	float const y = fullRange ? 1.0f : 255.0f / 219.0f;
	float const c = fullRange ? 1.0f : 255.0f / 224.0f;
	float const black = fullRange ? 0.0f : 16.0f / 255.0f, grey = 128.0f / 255.0f;
	float const rv = c * 2.0f * (1.0f - kr), bu = c * 2.0f * (1.0f - kb);
	float const gu = -bu * kb / kg, gv = -rv * kr / kg;
	return glmath::mat4(  // One column per line
		y, y, y, 0.0f,
		0.0f, gu, bu, 0.0f,
		rv, gv, 0.0f, 0.0f,
		-y * black - rv * grey, -y * black - (gu + gv) * grey, -y * black - bu * grey, 1.0f);
}
