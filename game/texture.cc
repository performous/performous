#include "texture.hh"

#include "attachedpicture.hh"
#include "configuration.hh"
#include "game.hh"
#include "graphic/video_driver.hh"
#include "graphic/window.hh"
#include "log.hh"
#include "screen.hh"
#include "svg.hh"
#include "texturejobqueue.hh"
#include "util.hh"

#include <cctype>
#include <cmath>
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

void Texture::load(Bitmap const& bitmap) {
	glutil::GLErrorChecker glerror("Texture::load");
	// Initialize dimensions
	m_width = static_cast<float>(bitmap.width);
	m_height = static_cast<float>(bitmap.height);
	if (!almostEqual(bitmap.ar, 0.0f) || (bitmap.width != 0 && bitmap.height != 0)) {
		float textureWidth = 0.0f;
		float textureHeight = 0.0f;
		float _ar = bitmap.ar;
		if (almostEqual(bitmap.ar, 0.0f)) {
			_ar =  m_width / m_height;
		}
		textureWidth = m_width / bitmap.renderScale() / Window::screenW();
		textureHeight = textureWidth / _ar;
		if (dimensions.w() < 0.0f || dimensions.h() < 0.0f) {
			dimensions = Dimensions(_ar).middle().center().fitInside(textureWidth, textureHeight);
// 			fitInside(textureWidth, textureHeight.rawValue());
		}
		else {
// 			dimensions = Dimensions(_ar).middle().center();
// 			.fixedHeight(1.0f);
		}
	}

	m_premultiplied = bitmap.linearPremul;
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(type(), id());

	// When texture area is small, bilinear filter the closest mipmap
	glTexParameteri(type(), GL_TEXTURE_MIN_FILTER, bitmap.isText() ? GL_NEAREST : GL_LINEAR_MIPMAP_NEAREST);
	// When texture area is large, bilinear filter the original
	glTexParameteri(type(), GL_TEXTURE_MAG_FILTER, bitmap.isText() ? GL_NEAREST : GL_LINEAR);
	if (!bitmap.isText()) glTexParameteri(type(), GL_TEXTURE_MAX_LEVEL, 4);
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
	if (!bitmap.isText()) glGenerateMipmap(type());
}

void Texture::draw(Window& window) const {
	if (empty()) return;
	// FIXME: This gets image alpha handling right but our ColorMatrix system always assumes premultiplied alpha
	// (will produce incorrect results for fade effects)
	glBlendFunc(m_premultiplied ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	draw(window, dimensions, TexCoords(tex.x1, tex.y1, tex.x2, tex.y2));
}

void Texture::draw(Window& window, glm::mat3 const& matrix) const {
	if (empty()) return;
	// FIXME: This gets image alpha handling right but our ColorMatrix system always assumes premultiplied alpha
	// (will produce incorrect results for fade effects)
	glBlendFunc(m_premultiplied ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	draw(window, dimensions, TexCoords(tex.x1, tex.y1, tex.x2, tex.y2), matrix);
}
