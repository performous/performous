#include "texture.hh"

#include "attachedpicture.hh"
#include "configuration.hh"
#include "game.hh"
#include "graphic/video_driver.hh"
#include "log.hh"
#include "screen.hh"
#include "svg.hh"
#include "texturejobqueue.hh"
#include "util.hh"

#include <cctype>
#include <stdexcept>
#include <sstream>
#include <type_traits>
#include <utility>
#include <vector>

Shader& getShader(Window& window, std::string const& name) {
	return window.shader(name);  // FIXME
}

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
	bool _w = (m_w >= 0.0f) && !std::isnan(m_w);
	bool _h = (m_h >= 0.0f) && !std::isnan(m_h);
	SpdLogger::notice(LogSystem::IMAGE, "Dimensions::initialized(): ar={:.4f}, width={}, height={}, _ar={}, _w={}, _h={}", m_ar, m_w, m_h, _ar, _w, _h);
	if (_ar && _w && _h) return InitStates::ALL;
	if (_w && _h) return InitStates::HEIGHTWIDTH;
	if (_ar) return InitStates::AR;
	return InitStates::NONE;
}

Dimensions& Dimensions::fitInternal(XScreenPos w, YScreenPos h, bool outside) {
	float xRatio, yRatio, factor;
	float containerWidth = w;
	float containerHeight = h.rawValue();

	switch (initialized()) {
		case InitStates::NONE: return *this; // No-op if uninitialized.
		case InitStates::ALL: [[fallthrough]];
		case InitStates::HEIGHTWIDTH:
			xRatio = containerWidth / m_w;
			yRatio = containerHeight / m_h.rawValue();
			break;
		case InitStates::AR: // Use dummy height and width, we only care about AR.
			m_h = h;
			yRatio = 1.0f;
			xRatio = yRatio * m_ar;
			m_w = h * m_ar;
			break;
	}
	if (outside) {
		factor = std::fmax(xRatio, yRatio);
	}
	else {
		factor = std::fmin(xRatio, yRatio);
	}
	m_w *= factor;
	m_h *= factor;
	return *this;
}

namespace {
/// Load a file from disk into a buffer
void load(Bitmap& bitmap, fs::path const& name) {
	try {
		auto const ext = toLower(name.extension().string());
		if (!fs::is_regular_file(name))
		{
			throw std::runtime_error("File not found: " + name.string());
		}
		else if (isAudioFile(name))
		{
			// Song covers and backgrounds can be the picture inside the song's audio file
			BinaryBuffer const picture = readAttachedPicture(name);
			ImageType const pictureType = getImageType(picture);
			if (pictureType == ImageType::JPEG)
				loadJPEG(bitmap, picture, name.string());
			else if (pictureType == ImageType::PNG)
				loadPNG(bitmap, picture, name.string());
			else if (pictureType == ImageType::WEBP)
				loadWEBP(bitmap, picture, name.string());
			else
				throw std::runtime_error("Unknown format of the picture in " + name.string());
		}
		else
		{
			const ImageType image_type{getImageType(name.string())};
			if (image_type == ImageType::SVG)
				loadSVG(bitmap, name);
			else if (image_type == ImageType::JPEG)
				loadJPEG(bitmap, name);
			else if (image_type == ImageType::PNG)
				loadPNG(bitmap, name);
			else if (image_type == ImageType::WEBP)
				loadWEBP(bitmap, name);
			else
				throw std::runtime_error("Unknown image file format: " + name.string());
		}
	}
	catch (std::exception& e) {
		SpdLogger::error(LogSystem::IMAGE, "Error loading texture, path={}, exception={}", name, e.what());
	}
}

void loadCover(Bitmap& bitmap, fs::path const& name) {
	load(bitmap, name);
	if (!isAudioFile(name)) return;
	try { bitmap.cropToSquare(); }
	catch (std::exception& e) { SpdLogger::error(LogSystem::IMAGE, "Error cropping cover, path={}, exception={}", name, e.what()); }
}

/// The one loader, created and destroyed by TextureLoader. Only used in this file.
std::unique_ptr<TextureJobQueue> gTextureLoader = nullptr;
}  // namespace

static_assert(std::is_same_v<TextureLoader::Ticket, TextureJobQueue::Ticket>, "texture.hh declares Ticket separately to avoid including texturejobqueue.hh");

TextureLoader::TextureLoader() {
	if (gTextureLoader) throw std::logic_error("Texture Loader initialized twice. There can be only one.");
	gTextureLoader = std::make_unique<TextureJobQueue>(load);
}

TextureLoader::~TextureLoader() { gTextureLoader.reset(); }

void updateTextures() { gTextureLoader->apply(); }

template <typename T> TextureLoader::Ticket loader(T* target, fs::path const& name, TextureJobQueue::LoadFunc load = nullptr) {
	// Temporarily add 1x1 pixel black texture
	Bitmap bitmap;
	bitmap.fmt = pix::Format::RGB;
	target->load(bitmap);
	// Ask the loader to retrieve the image. The callback only runs on the main thread, and ~Texture()
	// removes the job first, so it never runs for a destroyed Texture.
	return gTextureLoader->push(name, [target](Bitmap& bitmap){ target->load(bitmap); }, std::move(load));
}

Texture::Texture(fs::path const& filename, Use use) { m_loadTicket = (use == Use::COVER ? loader(this, filename, loadCover) : loader(this, filename)); }
Texture::~Texture() { if (m_loadTicket) gTextureLoader->remove(m_loadTicket); }

// Stuff for converting pix::Format into OpenGL enum values & other flags
namespace {
	struct PixFmt {
		PixFmt() = default;
		PixFmt(GLenum f, GLenum t, bool s): format(f), type(t), swap(s) {}
		GLenum format = GL_RGB;
		GLenum type = GL_UNSIGNED_BYTE;
		bool swap = false;  // Reverse byte order
	};
	struct PixFormats {
		typedef std::map<pix::Format, PixFmt> Map;
		Map m;
		PixFormats() {
			using namespace pix;
			m[Format::RGB] = PixFmt(GL_RGB, GL_UNSIGNED_BYTE, false);
			m[Format::BGR] = PixFmt(GL_BGR, GL_UNSIGNED_BYTE, true);
			m[Format::CHAR_RGBA] = PixFmt(GL_RGBA, GL_UNSIGNED_BYTE, false);
			m[Format::INT_ARGB] = PixFmt(GL_BGRA, GL_UNSIGNED_INT_8_8_8_8, true);
		}
	} pixFormats;
	PixFmt const& getPixFmt(pix::Format format) {
		PixFormats::Map::const_iterator it = pixFormats.m.find(format);
		if (it != pixFormats.m.end()) return it->second;
		throw std::logic_error("Unknown pixel format");
	}
	GLint internalFormat(bool linear) {
		return (!linear && GL_EXT_framebuffer_sRGB ? GL_SRGB_ALPHA : GL_RGBA);
	}
}

void Texture::load(Bitmap const& bitmap, bool isText) {
	glutil::GLErrorChecker glerror("Texture::load");
	// Initialize dimensions
	m_width = static_cast<float>(bitmap.width);
	m_height = static_cast<float>(bitmap.height);
	if (!floatingEqual(bitmap.ar, 0.0f) || (!floatingEqual(bitmap.width, 0.0f) && !floatingEqual(bitmap.height, 0.0f))) {
		dimensions = Dimensions(bitmap.ar).middle().center().fitInside(1.0f, 1.0f);
	}
	m_premultiplied = bitmap.linearPremul;

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(type(), id());

	// When texture area is small, bilinear filter the closest mipmap
	glTexParameteri(type(), GL_TEXTURE_MIN_FILTER, isText ? GL_LINEAR : GL_LINEAR_MIPMAP_NEAREST);
	// When texture area is large, bilinear filter the original
	glTexParameteri(type(), GL_TEXTURE_MAG_FILTER, isText ? GL_NEAREST : GL_LINEAR);
	if (!isText) glTexParameteri(type(), GL_TEXTURE_MAX_LEVEL, 4);
	glerror.check("glTexParameteri");

	// Anisotropy is potential trouble maker
	if (epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic")) {
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 16.0f);
		glerror.check("MAX_ANISOTROPY_EXT");
	}

	// Load the data into texture
	PixFmt const& f = getPixFmt(bitmap.fmt);
	glPixelStorei(GL_UNPACK_SWAP_BYTES, f.swap);
	glTexImage2D(type(), 0, internalFormat(bitmap.linearPremul), bitmap.width, bitmap.height, 0, f.format, f.type, bitmap.data());
	if (!isText) glGenerateMipmap(type());
}

void Texture::draw(Window& window) const {
	if (empty()) return;
	// FIXME: This gets image alpha handling right but our ColorMatrix system always assumes premultiplied alpha
	// (will produce incorrect results for fade effects)
	glBlendFunc(m_premultiplied ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	draw(window, dimensions, TexCoords(tex.x1.rawValue(), tex.y1.rawValue(), tex.x2.rawValue(), tex.y2.rawValue()));
}

void Texture::draw(Window& window, glmath::mat3 const& matrix) const {
	if (empty()) return;
	// FIXME: This gets image alpha handling right but our ColorMatrix system always assumes premultiplied alpha
	// (will produce incorrect results for fade effects)
	glBlendFunc(m_premultiplied ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	draw(window, dimensions, TexCoords(tex.x1.rawValue(), tex.y1.rawValue(), tex.x2.rawValue(), tex.y2.rawValue()), matrix);
}
