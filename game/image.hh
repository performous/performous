#pragma once

#include "fs.hh"
#include <cairo/cairo.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace pix { 
	enum class Format {
		INT_ARGB,  // Cairo's pixel format (SVG, text): premultiplied linear RGB (BGRA byte order)
		CHAR_RGBA,  // libpng w/ alpha: non-premul sRGB (RGBA byte order)
		RGB,  // libpng w/o alpha, libjpeg, ffmpeg: sRGB (RGB byte order, no padding)
		BGR  // OpenCV/webcam: sRGB (BGR byte order, no padding)
	}; 
}

struct Bitmap {
	/// Largest accepted width or height. Keeps w * h * 4 well within 32 bits and rejects images from untrusted files that would exhaust memory.
	static constexpr unsigned maxDimension = 16384;
	std::vector<unsigned char> buf;  // Pixel data if owned by Bitmap
	unsigned char* ptr;  // Pixel data if owned by someone else
	unsigned width, height;
	float ar;  // Aspect ratio
	double timestamp;  // Used for video frames
	pix::Format fmt;
	bool linearPremul;  // Is the data linear RGB and premultiplied (as opposed to sRGB and non-premultiplied)
	bool bottomFirst;  // Upside-down (only used for taking screenshots)
	Bitmap(unsigned char* ptr = nullptr, bool _isText = false): ptr(ptr), width(), height(), ar(), timestamp(), fmt(pix::Format::CHAR_RGBA), linearPremul(), bottomFirst(), m_isText(_isText) {}
	void resize(unsigned w, unsigned h) {
		const uint64_t sizeCheck = static_cast<uint64_t>(w) * h * 4;
		if (sizeCheck > std::numeric_limits<uint32_t>::max()) throw std::runtime_error("Image too large: " + std::to_string(w) + "x" + std::to_string(h));
		if (!ptr) buf.resize(std::size_t{w} * h * 4); else buf.clear();
		width = w;
		height = h;
		ar = float(w) / float(h);
	}
	void swap(Bitmap& b) {
		if (ptr || b.ptr) throw std::logic_error("Cannot Bitmap::swap foreign pointers.");
		buf.swap(b.buf);
		std::swap(width, b.width);
		std::swap(height, b.height);
		std::swap(ar, b.ar);
		std::swap(timestamp, b.timestamp);
		std::swap(fmt, b.fmt);
		std::swap(m_isText, b.m_isText);
		std::swap(linearPremul, b.linearPremul);
	}
	unsigned char const* data() const { return ptr ? ptr : buf.data(); }
	unsigned char* data() { return ptr ? ptr : buf.data(); }
	void copyFromCairo(cairo_surface_t* surface);
	void crop(const unsigned newWidth, const unsigned newHeight, const unsigned x, const unsigned y);
	void cropToSquare();  ///< Keep the middle. Pictures that are nearly square already are left as they are.
	float renderScale() const;
	bool isText() const { return m_isText; }
  private:
	bool m_isText;
};

enum class ImageType { UNKNOWN, BMP, GIF, ICON, PNG, JPEG, SVG, WEBP, _INVALID };  // Types of images we can identify
const std::vector<std::string> ImageTypeMime{ "application/octet-stream", "image/bmp", "image/gif", "image/x-icon", "image/png", "image/jpg", "image/svg+xml", "image/webp" };  // Ordering must match ImageType


ImageType getImageType(const std::string &filePath);            ///< Looks inside the file, returning image type
ImageType getImageType(BinaryBuffer const& data);                ///< Looks inside an image file that is already in memory
const std::string &getImageMimeType(const std::string &filePath);   ///< Looks inside the file, returning image MIME-type

// The total number of bytes per line (stride) may be specified. By default no padding at end of line is assumed.
void writePNG(fs::path const& filename, Bitmap const& bitmap, unsigned stride = 0);
void loadPNG(Bitmap& bitmap, fs::path const& filename);
void loadJPEG(Bitmap& bitmap, fs::path const& filename);
void loadWEBP(Bitmap& bitmap, fs::path const& filename);
/// Decode an image file that is already in memory; name is only used in messages
void loadPNG(Bitmap& bitmap, BinaryBuffer const& data, std::string const& name);
void loadJPEG(Bitmap& bitmap, BinaryBuffer const& data, std::string const& name);
void loadWEBP(Bitmap& bitmap, BinaryBuffer const& data, std::string const& name);

