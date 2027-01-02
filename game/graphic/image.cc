#include "image.hh"

#include "../configuration.hh"
#include "../fs.hh"
#include "../log.hh"
#include "window.hh"

#include <jpeglib.h>
#include <png.h>
#include <webp/decode.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>

namespace {
	struct CacheInfo {
		float factor;
		float hiDPIScale;
	};

	std::optional<CacheInfo> parseCacheFilename(std::string_view filename) {
		if (filename.empty()) {
			return std::nullopt;
		}

		// Matches: <filename>.cache_<lod:.1f>@<scale:.2f>x.premul.png
		static const std::regex pattern{
			R"(.+\.cache_(\d+\.\d)@(\d\.?\d+)x\.premul\.png)"
		};

		std::cmatch match;
		if (!std::regex_match(filename.data(), filename.data() + filename.size(), match, pattern)) {
			return std::nullopt;
		}

		CacheInfo info{};
		try {
			info.factor = sconv<float>(match[1].str());
			info.hiDPIScale = sconv<float>(match[2].str());
		}
		catch (std::invalid_argument const&) {
			return std::nullopt;
		}
		return info;
	}

	void writePngHelper(png_structp pngPtr, png_bytep data, png_size_t length) {
		static_cast<std::ostream*>(png_get_io_ptr(pngPtr))->write((char*)data, static_cast<std::streamsize>(length));
	}

	void readPngHelper(png_structp pngPtr, png_bytep data, png_size_t length) {
		static_cast<std::istream*>(png_get_io_ptr(pngPtr))->read((char*)data, static_cast<std::streamsize>(length));
	}
	// The functions that call setjmp only call libpng or libjpeg. A library error longjmps back
	// to their setjmp, which would skip the destructors of any C++ object created in between.
	// They must not be inlined, or the setjmp would end up in a caller that does own such objects.
#ifdef _MSC_VER
	#define SETJMP_FUNCTION __declspec(noinline)
	#pragma warning(push)
	#pragma warning(disable: 4611)  // setjmp with C++ objects: the SETJMP_FUNCTIONs create none.
#else
	#define SETJMP_FUNCTION __attribute__((noinline))
#endif
	SETJMP_FUNCTION void readPNGHeader(png_structp pngPtr, png_infop infoPtr, std::istream& file) {
		if (setjmp(png_jmpbuf(pngPtr))) throw std::runtime_error("Reading PNG failed");
		png_set_read_fn(pngPtr, static_cast<png_voidp>(&file), readPngHelper);
		png_read_info(pngPtr, infoPtr);
		png_set_expand(pngPtr);  // Expand everything to RGB(A)
		png_set_strip_16(pngPtr);  // Strip everything down to 8 bit/component
		png_set_gray_to_rgb(pngPtr);  // Convert even grayscale to RGB(A)
		png_set_filler(pngPtr, 0xFF, PNG_FILLER_AFTER); // Add alpha channel if it is missing
	}

	SETJMP_FUNCTION void readPNGRows(png_structp pngPtr, std::vector<png_bytep>& rows) {
		if (setjmp(png_jmpbuf(pngPtr))) throw std::runtime_error("Reading PNG failed");
		png_read_image(pngPtr, &rows[0]);
	}

	SETJMP_FUNCTION void writePNG_internal(png_structp pngPtr, png_infop infoPtr, std::ofstream& file, unsigned w, unsigned h, int colorType, std::vector<png_bytep>& rows) {
		// There must be no objects initialized within this function because longjmp will mess them up
		if (setjmp(png_jmpbuf(pngPtr))) throw std::runtime_error("Writing PNG failed");
		png_set_write_fn(pngPtr, &file, writePngHelper, nullptr);
		png_set_IHDR(pngPtr, infoPtr, w, h, 8, colorType, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
		png_write_info(pngPtr, infoPtr);
		png_write_image(pngPtr, &rows[0]);
		png_write_end(pngPtr, nullptr);
	}

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable: 4324)  // Padding before setjmp_buffer, which MSVC aligns to 16 bytes; pub must stay first.
#endif
	struct my_jpeg_error_mgr {
		struct jpeg_error_mgr pub;	/* "public" fields */
		jmp_buf setjmp_buffer;	/* for return to caller */
	};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

	typedef struct my_jpeg_error_mgr * my_jpeg_error_mgr_ptr;

	static inline void my_jpeg_error_exit(j_common_ptr cinfo) {
		my_jpeg_error_mgr_ptr myerr = (my_jpeg_error_mgr_ptr) cinfo->err;
		(*cinfo->err->output_message) (cinfo);
		longjmp(myerr->setjmp_buffer, 1);
	}

	#if JPEG_LIB_VERSION < 80 && !defined(MEM_SRCDST_SUPPORTED)
	// Implementation of jpeg_mem_src from
	// http://stackoverflow.com/questions/5280756/libjpeg-ver-6b-jpeg-stdio-src-vs-jpeg-mem-src

	/* Read JPEG image from a memory segment */
	static void init_source(j_decompress_ptr /*cinfo*/) {}
	static boolean fill_input_buffer(j_decompress_ptr /*cinfo*/) {
		//ERREXIT(cinfo, JERR_INPUT_EMPTY);
		return true;
	}
	static void skip_input_data(j_decompress_ptr cinfo, long num_bytes) {
		auto src = static_cast<jpeg_source_mgr*>(cinfo->src);
		if (num_bytes > 0) {
			src->next_input_byte += num_bytes;
			src->bytes_in_buffer -= num_bytes;
		}
	}
	static void term_source(j_decompress_ptr /*cinfo*/) {}
	static void jpeg_mem_src(j_decompress_ptr cinfo, void* buffer, long nbytes) {
		if (!cinfo->src) {   /* first time for this JPEG object? */
			cinfo->src = static_cast<jpeg_source_mgr*>(
			  (*cinfo->mem->alloc_small) ((j_common_ptr)cinfo, JPOOL_PERMANENT, sizeof(jpeg_source_mgr))
			);
		}
		auto src = static_cast<jpeg_source_mgr*>(cinfo->src);
		src->init_source = init_source;
		src->fill_input_buffer = fill_input_buffer;
		src->skip_input_data = skip_input_data;
		src->resync_to_restart = jpeg_resync_to_restart; /* use default method */
		src->term_source = term_source;
		src->bytes_in_buffer = nbytes;
		src->next_input_byte = static_cast<JOCTET*>(buffer);
	}
	#endif

	/// Creates the decompressor and reads the header. Returns false on a libjpeg error.
	SETJMP_FUNCTION bool readJPEGHeader(jpeg_decompress_struct& cinfo, my_jpeg_error_mgr& jerr, unsigned char const* data, std::size_t size) {
		if (setjmp(jerr.setjmp_buffer)) return false;
		jpeg_create_decompress(&cinfo);
		jpeg_mem_src(&cinfo, const_cast<unsigned char*>(data), static_cast<long unsigned>(size));  // Not const in older versions of libjpeg
		if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) return false;
		if (cinfo.num_components == 1) {
			cinfo.out_color_space = JCS_RGB;  // Monochrome images will be promoted to RGB (wasteful, but simple)
		}
		jpeg_start_decompress(&cinfo);
		return true;
	}

	/// Decodes all rows into out, stride bytes apart. Returns false on a libjpeg error.
	SETJMP_FUNCTION bool readJPEGRows(jpeg_decompress_struct& cinfo, my_jpeg_error_mgr& jerr, unsigned char* out, unsigned stride) {
		if (setjmp(jerr.setjmp_buffer)) return false;
		while (cinfo.output_scanline < cinfo.output_height) {
			unsigned char* row = out + std::size_t{cinfo.output_scanline} * stride;
			jpeg_read_scanlines(&cinfo, &row, 1);
		}
		return true;
	}
#ifdef _MSC_VER
	#pragma warning(pop)
#endif

	void loadPNG(Bitmap& bitmap, std::istream& file) {
		png_structp pngPtr = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
		if (!pngPtr) throw std::runtime_error("png_create_read_struct failed");
		png_infop infoPtr = nullptr;
		struct Cleanup {
			png_structpp pngPP;
			png_infopp infoPP;
			Cleanup(png_structp& pngP, png_infop& infoP): pngPP(&pngP), infoPP(&infoP) {}
			~Cleanup() { png_destroy_read_struct(pngPP, infoPP, (png_infopp)nullptr); }
		} cleanup(pngPtr, infoPtr);
		infoPtr = png_create_info_struct(pngPtr);
		if (!infoPtr) throw std::runtime_error("png_create_info_struct failed");
		readPNGHeader(pngPtr, infoPtr, file);
		bitmap.resize(png_get_image_width(pngPtr, infoPtr), png_get_image_height(pngPtr, infoPtr));
		std::vector<png_bytep> rows(bitmap.height);
		for (unsigned y = 0; y < bitmap.height; ++y) rows[y] = reinterpret_cast<png_bytep>(&bitmap.buf[std::size_t{y} * bitmap.width * 4]);
		readPNGRows(pngPtr, rows);
	}

	/// Recognises the binary image formats by the first bytes of the file
	ImageType imageTypeFromMagic(std::array<unsigned char, 12> const& buffer) {
		auto match = [](const auto& buf, const std::vector<unsigned char>& sig, size_t offset = 0) {
			return std::equal(sig.begin(), sig.end(), buf.begin() + offset);
		};

		if (match(buffer, {0xff, 0xd8}))
			return ImageType::JPEG;

		if (match(buffer, {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a}))
			return ImageType::PNG;

		// WebP "magic number" is split in two, but the first part "RIFF" is common for different
		// files, so we must check both parts
		if (match(buffer, {0x52, 0x49, 0x46, 0x46}) && match(buffer, {0x57, 0x45, 0x42, 0x50}, 8))
			return ImageType::WEBP;

		if(match(buffer, {0x47, 0x49, 0x46, 0x38, 0x37, 0x61}) || match(buffer, {0x47, 0x49, 0x46, 0x38, 0x39, 0x61}))
			return ImageType::GIF;  // GIF87a, GIF89a

		if(match(buffer, {0x00, 0x00, 0x01, 0x00}))
			return ImageType::ICON;  // Windows icon file

		if(match(buffer, {0x42, 0x4D}))
			return ImageType::BMP;  // Windows bmp/dib file

		return ImageType::UNKNOWN;
	}
}

void writePNG(fs::path const& filename, Bitmap const& img, unsigned stride) {
	auto name = filename.string();
	// We use PNG in a non-standard way, with premultiplied alpha, signified by .premul.png extension.
	SpdLogger::debug(LogSystem::IMAGE, "Saving PNG file, path={}", name);

	std::vector<png_bytep> rows(img.height);
	// Determine color type and bytes per pixel
	unsigned char bpp;
	int colorType;
	switch (img.fmt) {
		case pix::Format::RGB: bpp = 3; colorType = PNG_COLOR_TYPE_RGB; break;
		case pix::Format::CHAR_RGBA: bpp = 4; colorType = PNG_COLOR_TYPE_RGBA; break;
		case pix::Format::BGR:
		case pix::Format::INT_ARGB:
		default:
			// Byte order would need to be changed for other formats and we don't currently need them...
			throw std::logic_error("Unsupported pixel format in writePNG_internal");
	}
	// Construct row pointers
	bool reverse = img.bottomFirst;
	if (stride == 0) stride = img.width * bpp;
	for (unsigned y = 0; y < img.height; ++y) {
		unsigned row = reverse ? img.height - 1 - y : y;
		rows[y] = (png_bytep)(&img.data()[std::size_t{row} * stride]);
	}
	// Initialize libpng structures
	png_structp pngPtr = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
	if (!pngPtr) throw std::runtime_error("png_create_read_struct failed");
	png_infop infoPtr = nullptr;
	struct Cleanup {
		png_structpp pngPP;
		png_infopp infoPP;
		Cleanup(png_structp& pngP, png_infop& infoP): pngPP(&pngP), infoPP(&infoP) {}
		~Cleanup() { png_destroy_write_struct(pngPP, infoPP); }
	} cleanup(pngPtr, infoPtr);
	infoPtr = png_create_info_struct(pngPtr);
	if (!infoPtr) throw std::runtime_error("png_create_info_struct failed");
	png_set_gAMA(pngPtr, infoPtr, img.linearPremul ? 1.0f : 2.2f);
	// Write file
	std::ofstream file(name, std::ios::binary);
	writePNG_internal(pngPtr, infoPtr, file, img.width, img.height, colorType, rows);
}

void loadPNG(Bitmap& bitmap, fs::path const& filename) {
	SpdLogger::debug(LogSystem::IMAGE, "Loading PNG file, path={}", filename);
	float renderScale = 1.0f;
	// A hack to assume linear premultiplied data if file extension is .premul.png (used for cached SVGs)
	if (filename.stem().extension() == ".premul") {
		bitmap.linearPremul = true;
		const auto scaleData = parseCacheFilename(filename.filename().string());
		if (scaleData) {
			renderScale = scaleData.value().factor * scaleData.value().hiDPIScale;
		}
	}
	std::ifstream file(filename.string(), std::ios::binary);
	bitmap.renderScale = renderScale;
	loadPNG(bitmap, file);
}

void loadPNG(Bitmap& bitmap, BinaryBuffer const& data, std::string const& name) {
	SpdLogger::debug(LogSystem::IMAGE, "Loading PNG image from {}", name);
	std::istringstream stream(std::string(data.begin(), data.end()), std::ios::binary);
	loadPNG(bitmap, stream);
}

void loadJPEG(Bitmap& bitmap, fs::path const& filename) {
	loadJPEG(bitmap, readFile(filename), filename.string());
}

void loadJPEG(Bitmap& bitmap, BinaryBuffer const& data, std::string const& name) {
	SpdLogger::debug(LogSystem::IMAGE, "Loading JPEG image from {}", name);
	bitmap.fmt = pix::Format::RGB;
	struct my_jpeg_error_mgr jerr;
	jpeg_decompress_struct cinfo{};  // Zeroed, so destroying it is safe even if creating it failed
	cinfo.err = jpeg_std_error(&jerr.pub);
	jerr.pub.error_exit = my_jpeg_error_exit;
	struct Cleanup {
		jpeg_decompress_struct& cinfo;
		~Cleanup() { jpeg_destroy_decompress(&cinfo); }
	} cleanup{cinfo};
	if (!readJPEGHeader(cinfo, jerr, data.data(), data.size()))
		throw std::runtime_error("Error in libjpeg when reading the header of " + name);
	bitmap.resize(cinfo.output_width, cinfo.output_height);
	unsigned stride = (bitmap.width * 3 + 3) & ~3u;  // Number of bytes per row (word-aligned)
	if (!readJPEGRows(cinfo, jerr, &bitmap.buf[0], stride))
		throw std::runtime_error("Error in libjpeg when decoding " + name);
}

/**
  * \brief    Load a WEBP image from the given filename.  Throws a std::runtime_error on any error
  *
  * \note     The support for WebP is compile-time optional.  If the library is found, it is 
  *           used, otherwise this function is stubbed-out to simply raise an error.
  *
  * \param[out] bitmap    Target obejct for the pixel data
  * \param[in]  filename  Path to load the image from
  *
  */
void loadWEBP(Bitmap& bitmap, fs::path const& filename) {
	loadWEBP(bitmap, readFile(filename), filename.string());
}

void loadWEBP(Bitmap& bitmap, BinaryBuffer const& webpData, std::string const& name) {
	SpdLogger::debug(LogSystem::IMAGE, "Loading WEBP image from {}", name);
    static WebPDecoderConfig webpConfig;
    static bool webpConfigured{false};

	if (!webpConfigured)
	{
		// The WEBP decoder needs a pre-configuration step
		if (!WebPInitDecoderConfig(&webpConfig))
		{
			throw std::runtime_error("Failed to Initialise WEBP Decoder");
		}
		webpConfigured = true;  // configured OK
	}

	int width;
	int height;
	if (!WebPGetInfo(webpData.data(), webpData.size(), &width, &height) || !(width > 0 && height > 0))
	{
		throw std::runtime_error("Failed Checking WEBP file"); // The image loader only catches std::runtime_error
	}

	std::uint8_t *rawPixelData = WebPDecodeRGBA(webpData.data(), webpData.size(), &width, &height);
	if (rawPixelData)
	{
		unsigned width_u = static_cast<unsigned>(width);  // MacOS build needs unsigned
		unsigned height_u = static_cast<unsigned>(height);
		bitmap.resize(width_u, height_u); 
		std::memcpy(bitmap.data(), rawPixelData, 4*width_u*height_u);
		WebPFree(rawPixelData); 
		return; // all ok
	}
	else
	{
		throw std::runtime_error("Failed Decoding WEBP file");
	}
}
  
/**  
  * \brief    Given a filename, look inside the file to determine what sort of image it is
  *
  * \note     Magic Numbers listed in https://en.wikipedia.org/wiki/List_of_file_signatures
  * \returns  ImageType, or ImageType::UNKNOWN
  */
ImageType getImageType(const std::string &filePath) 
{
	std::ifstream fin(filePath, std::ios::binary);
	std::array<unsigned char, 12> buffer{};
	
	if (fin) {
		// reading the first 12 bytes of the file into the buffer
		fin.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
		if (static_cast<size_t>(fin.gcount()) < buffer.size()) {
			return ImageType::UNKNOWN;
		}
	}

	ImageType const type = imageTypeFromMagic(buffer);
	if (type != ImageType::UNKNOWN) return type;

	// SVG is multiline text
	fin.seekg(0, std::ios::beg);
	std::string line;
	while (std::getline(fin, line)) {
		if (line.find("<svg") != std::string::npos) {
			return ImageType::SVG;
		}
	}

	// TIFF images; GIMP xcf; newer versions of JPEG; many more?

	// If we reach here, the file is not recognized
	return ImageType::UNKNOWN;
}

ImageType getImageType(BinaryBuffer const& data) {
	std::array<unsigned char, 12> buffer{};
	if (data.size() < buffer.size()) return ImageType::UNKNOWN;
	std::copy_n(data.begin(), buffer.size(), buffer.begin());
	return imageTypeFromMagic(buffer);
}

/**
  * \returns The Image MIME type of the given file, or "application/octet-stream"
  */
const std::string &getImageMimeType(const std::string &filePath) 
{
	ImageType imType = getImageType(filePath);
	if ( imType >= ImageType::BMP && imType < ImageType::_INVALID )
		return ImageTypeMime[static_cast<size_t>(imType)];
	return ImageTypeMime[static_cast<size_t>(ImageType::UNKNOWN)];
}

void Bitmap::crop(const unsigned newWidth, const unsigned newHeight, const unsigned x, const unsigned y) {
	if (ptr) throw std::logic_error("Cannot Bitmap::crop foreign pointers.");
	if (x + newWidth > this->width || y + newHeight > this->height)
		throw std::logic_error("Cannot crop to a size bigger then source image.");

	unsigned char bpp;
	switch (fmt) {
	case pix::Format::INT_ARGB: bpp = 4; break; // Correct?
	case pix::Format::BGR: bpp = 3; break;
	case pix::Format::RGB: bpp = 3; break;
	case pix::Format::CHAR_RGBA: bpp = 4; break;
	default: throw std::logic_error("Unsupported picture format.");
	}

	// Rows are word-aligned, as OpenGL expects them
	std::size_t const oldStride = (std::size_t{width} * bpp + 3) & ~std::size_t{3};
	std::size_t const newStride = (std::size_t{newWidth} * bpp + 3) & ~std::size_t{3};
	for (unsigned row = 0; row < newHeight; row++) {
		std::memmove(&buf[row * newStride], &buf[(y + row) * oldStride + std::size_t{x} * bpp], std::size_t{newWidth} * bpp);
	}
	resize(newWidth, newHeight);
}

void Bitmap::cropToSquare() {
	unsigned const size = std::min(width, height);
	if (size == 0 || std::max(width, height) * 10 <= size * 11) return;
	crop(size, size, (width - size) / 2, (height - size) / 2);
}

