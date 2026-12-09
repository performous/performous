#pragma once

#include "graphic/glutil.hh"
#include "image.hh"
#include "log.hh"
#include "screenpos.hh"

#include <cairo.h>
#include <fmt/format.h>

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

/// class for geometry stuff
class Dimensions {
	enum class InitStates { NONE, AR, HEIGHTWIDTH, ALL };

  public:
	/** Initialize with aspect ratio but no size, centered at screen center. **/
	Dimensions(float ar_ = 0.0f): m_ar(ar_), m_x(), m_w(-1337.0f), m_y(), m_h(-1337.0f), m_xAnchor(), m_screenXAnchor(), m_yAnchor(), m_screenYAnchor()  {}
	/** Initialize with top-left corner and width & height **/
	Dimensions(XScreenPos x1, YScreenPos y1, XScreenPos w, YScreenPos h): m_ar(), m_x(x1), m_w(w), m_y(y1), m_h(h), m_xAnchor(XAnchor::LEFT), m_screenXAnchor(), m_yAnchor(YAnchor::TOP), m_screenYAnchor() {
	m_ar = m_w.rawValue() / m_h.rawValue();
	SpdLogger::notice(LogSystem::IMAGE, "initialized dimensions from: x1: {}, y1: {}, w: {}, h: {}... ar is: {}", x1, y1, w, h, m_ar);
	}
	/// sets middle
	Dimensions& middle(XScreenPos x = 0.0f, bool keepAnchor = false);
	/// sets left
	Dimensions& left(XScreenPos x = 0.0f, bool keepAnchor = false);
	/// sets right
	Dimensions& right(XScreenPos x = 0.0f, bool keepAnchor = false);
	/// sets center
	Dimensions& center(YScreenPos y = 0.0f, bool keepAnchor = false);
	/// sets top
	Dimensions& top(YScreenPos y = 0.0f, bool keepAnchor = false);
	/// sets bottom
	Dimensions& bottom(YScreenPos y = 0.0f, bool keepAnchor = false);
	/// reset aspect ratio and switch to fixed width mode
	Dimensions& ar(float ar);
	/// fixes width
	Dimensions& fixedWidth(XScreenPos w);
	/// fixes height
	Dimensions& fixedHeight(YScreenPos h);
	/// implementation of fit functions.
	Dimensions& fitInternal(XScreenPos w, YScreenPos h, bool outside = false);
	/// fits inside
	Dimensions& fitInside(XScreenPos w = 1.0f, YScreenPos h = 1.0f);
	/// fits outside
	Dimensions& fitOutside(XScreenPos w = 1.0f, YScreenPos h = 1.0f);
	/// stretches dimensions
	Dimensions& stretch(XScreenPos w, YScreenPos h);
	/// sets screen center
	Dimensions& screenCenter(YScreenPos y = 0.0f);
	/// sets screen top
	Dimensions& screenTop(YScreenPos y = 0.0f);
	/// sets screen bottom
	Dimensions& screenBottom(YScreenPos y = 0.0f);
	/// sets screen middle
	Dimensions& screenMiddle(XScreenPos x = 0.0f);
	/// sets screen left
	Dimensions& screenLeft(XScreenPos x = 0.0f);
	/// sets screen right
	Dimensions& screenRight(XScreenPos x = 0.0f);
	/// move the object without affecting anchoring
	Dimensions& move(XScreenPos x, YScreenPos y);
	/// returns ar
	float ar() const;
	/// returns left
	XScreenPos x1() const;
	/// returns top
	YScreenPos y1() const;
	/// returns right
	XScreenPos x2() const;
	/// returns bottom
	YScreenPos y2() const;
	/// returns x center
	XScreenPos xc() const;
	/// returns y center
	YScreenPos yc() const;
	/// returns widths
	XScreenPos w() const;
	/// returns height
	YScreenPos h() const;
	friend struct fmt::formatter<class Dimensions>;

	XScreenPos screenX() const;
	YScreenPos screenY() const;
  private:
	float m_ar = 0.0f;
	XScreenPos m_x, m_w;
	YScreenPos m_y, m_h;
	enum class XAnchor { MIDDLE, LEFT, RIGHT } m_xAnchor, m_screenXAnchor;
	enum class YAnchor { CENTER, TOP, BOTTOM } m_yAnchor, m_screenYAnchor;
	InitStates initialized() const;
};

/// texture coordinates
struct TexCoords {
	XScreenPos x1; ///< left
	YScreenPos y1; ///< top
	XScreenPos x2; ///< right
	YScreenPos y2; ///< bottom
	/// constructor
	TexCoords(float x1_ = 0.0f, float y1_ = 0.0f, float x2_ = 1.0f, float y2_ = 1.0f):
	  x1(x1_), y1(y1_), x2(x2_), y2(y2_) {}
	bool outOfBounds() const {
		return test(x1) || test(y1) || test(x2) || test(y2);
	}
private:
	static bool test(float x) { 
		return (!almostEqual(x, 0.0f) && x < 0.0f) || (!almostEqual(x, 1.0f) && x > 1.0f);
		}
};

Shader& getShader(Window&, std::string const& name);

/** @short A RAII wrapper for allocating/deallocating OpenGL texture ID **/
template <GLenum Type> class OpenGLTexture {
  public:
	OpenGLTexture(const OpenGLTexture&) = delete;
	const OpenGLTexture& operator=(const OpenGLTexture&) = delete;
	/// return Type
	static GLenum type() { return Type; };
	static Shader& shader(Window& window) { return getShader(window, "texture"); }
	OpenGLTexture(): m_id() { glGenTextures(1, &m_id); }
	~OpenGLTexture() { glDeleteTextures(1, &m_id); }
	/// returns id
	GLuint id() const { return m_id; };
	/// draw in given dimensions, with given texture coordinates
	void draw(Window&, Dimensions const& dim, TexCoords const& tex = TexCoords()) const;
	void draw(Window&, Dimensions const& dim, TexCoords const& tex, glmath::mat3 const& matrix) const;
	/// draw a subsection of the orig dimensions, cropping by tex
	void drawCropped(Window&, Dimensions const& orig, TexCoords const& tex) const;
  private:
	GLuint m_id;
};

/** @short A RAII wrapper for binding to a texture (using it, modifying it) **/
class UseTexture {
  public:
	UseTexture(const UseTexture&) = delete;
	const UseTexture& operator=(const UseTexture&) = delete;
	/// constructor
	template <GLenum Type> UseTexture(Window& window, OpenGLTexture<Type> const& tex):
	  m_shader(
		  /* hack of the year */
		  (glutil::GLErrorChecker("UseTexture"), glActiveTexture(GL_TEXTURE0),
		  glBindTexture(Type, tex.id()), tex.shader(window))) {
	  }

  private:
	UseShader m_shader;
};

template <GLenum Type> void OpenGLTexture<Type>::draw(Window& window, Dimensions const& dim, TexCoords const& tex) const {
	glutil::GLErrorChecker glerror("OpenGLTexture::draw()");
	glutil::VertexArray va;

	UseTexture texture(window, *this);
	glerror.check("texture");

	// The texture wraps over at the edges (repeat)
	const bool repeating = tex.outOfBounds();
	glTexParameteri(type(), GL_TEXTURE_WRAP_S, repeating ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(type(), GL_TEXTURE_WRAP_T, repeating ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glerror.check("repeat mode");

	va.texCoord(tex.x1.rawValue(), tex.y1.rawValue()).vertex(dim.x1(), dim.y1().rawValue());
	va.texCoord(tex.x2.rawValue(), tex.y1.rawValue()).vertex(dim.x2(), dim.y1().rawValue());
	va.texCoord(tex.x1.rawValue(), tex.y2.rawValue()).vertex(dim.x1(), dim.y2().rawValue());
	va.texCoord(tex.x2.rawValue(), tex.y2.rawValue()).vertex(dim.x2(), dim.y2().rawValue());
// 	SpdLogger::notice(LogSystem::OPENGL, "draw(Window&, Dimensions&, TexCoords&, mat3&): tex x1: {}, x2: {}, y1: {}, y2:{}", tex.x1, tex.x2, tex.y1, tex.y2);
	va.draw();
}

template <GLenum Type> void OpenGLTexture<Type>::draw(Window& window, Dimensions const& dim, TexCoords const& tex, glmath::mat3 const& matrix) const {
	glutil::GLErrorChecker glerror("OpenGLTexture::draw()");
	glutil::VertexArray va;

	UseTexture texture(window, *this);
	glerror.check("texture");

	// The texture wraps over at the edges (repeat)
	const bool repeating = tex.outOfBounds();
	glTexParameteri(type(), GL_TEXTURE_WRAP_S, repeating ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(type(), GL_TEXTURE_WRAP_T, repeating ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glerror.check("repeat mode");

	auto const v0 = matrix * glmath::vec3(dim.x1(), dim.y1().rawValue(), 1.0f);
	auto const v1 = matrix * glmath::vec3(dim.x2(), dim.y1().rawValue(), 1.0f);
	auto const v2 = matrix * glmath::vec3(dim.x1(), dim.y2().rawValue(), 1.0f);
	auto const v3 = matrix * glmath::vec3(dim.x2(), dim.y2().rawValue(), 1.0f);

	va.texCoord(tex.x1.rawValue(), tex.y1.rawValue()).vertex(v0);
	va.texCoord(tex.x2.rawValue(), tex.y1.rawValue()).vertex(v1);
	va.texCoord(tex.x1.rawValue(), tex.y2.rawValue()).vertex(v2);
	va.texCoord(tex.x2.rawValue(), tex.y2.rawValue()).vertex(v3);
	va.draw();
}

template <GLenum Type> void OpenGLTexture<Type>::drawCropped(Window& window, Dimensions const& orig, TexCoords const& tex) const {
	Dimensions dim(
	  orig.x1() + tex.x1 * orig.w(),
	  YScreenPos(orig.y1() + tex.y1 * orig.h()),
	  orig.w() * (tex.x2 - tex.x1),
	  YScreenPos(orig.h() * (tex.y2 - tex.y1))
	);
	draw(window, dim, tex);
}

void updateTextures();

/// A RAII wrapper for texture loading worker thread. There must be exactly one (global) instance whenever any Textures exist.
/// It must outlive every Texture created from a file: a Texture destroyed after it would dereference a null loader.
class TextureLoader {
public:
	using Ticket = std::uint64_t;  ///< Identifies one load request; never reused, 0 means none
	TextureLoader();
	~TextureLoader();
};

/**
* @short High level texture/image wrapper on top of OpenGLTexture
**/
class Texture: public OpenGLTexture<GL_TEXTURE_2D> {
public:
	struct Impl;
	/// dimensions
	Dimensions dimensions;
	/// texture coordinates
	TexCoords tex;
	Texture() = default;
	/// What a texture is for. A cover that is a picture inside an audio file is cropped to a square (see Bitmap::cropToSquare).
	enum class Use { NORMAL, COVER };
	/// creates texture from file
	Texture(fs::path const& filename, Use use = Use::NORMAL);
	~Texture();
	bool empty() const { return m_width * m_height == 0.f; } ///< Test if the loading has failed
	/// draws texture
	void draw(Window&) const;
	void draw(Window&, glmath::mat3 const&) const;
	using OpenGLTexture<GL_TEXTURE_2D>::draw;
	/// loads texture into buffer
	void load(Bitmap const& bitmap, bool isText = false);
	float width() const { return m_width; }
	float height() const { return m_height; }
private:
	float m_width = 0.f;
	float m_height = 0.f;
	bool m_premultiplied = true;
	std::string _file;
	TextureLoader::Ticket m_loadTicket = 0;  ///< The TextureLoader job loading this texture's file (0 if none)
};

template <>
struct fmt::formatter<class Dimensions> : fmt::formatter<std::string> {
	auto format(Dimensions dim, format_context &ctx) const -> decltype(ctx.out()) {
		std::string xAnchor, yAnchor, screenXAnchor, screenYAnchor;
		switch (dim.m_xAnchor) {
		case Dimensions::XAnchor::MIDDLE:
			xAnchor = "MIDDLE";
			break;
		case Dimensions::XAnchor::LEFT:
			xAnchor = "LEFT";
			break;
		case Dimensions::XAnchor::RIGHT:
			xAnchor = "RIGHT";
			break;
		}
		switch (dim.m_screenXAnchor) {
		case Dimensions::XAnchor::MIDDLE:
			screenXAnchor = "MIDDLE";
			break;
		case Dimensions::XAnchor::LEFT:
			screenXAnchor = "LEFT";
			break;
		case Dimensions::XAnchor::RIGHT:
			screenXAnchor = "RIGHT";
			break;
		}
		switch (dim.m_yAnchor) {
		case Dimensions::YAnchor::CENTER:
			yAnchor = "CENTER";
			break;
		case Dimensions::YAnchor::TOP:
			yAnchor = "TOP";
			break;
		case Dimensions::YAnchor::BOTTOM:
			yAnchor = "BOTTOM";
			break;
		}
		switch (dim.m_screenYAnchor) {
		case Dimensions::YAnchor::CENTER:
			screenYAnchor = "CENTER";
			break;
		case Dimensions::YAnchor::TOP:
			screenYAnchor = "TOP";
			break;
		case Dimensions::YAnchor::BOTTOM:
			screenYAnchor = "BOTTOM";
			break;
		}
		return format_to(ctx.out(),
			"Dimensions:\n"
			"{15}m_x: {0}, m_y: {1}\n"
			"{15}x1: {2}, x2: {3}, xc: {4}\n"
			"{15}y1: {5}, y2: {6}, yc: {7}\n"
			"{15}w: {8}, h: {9}, ar: {10}\n"
			"{15}XAnchor: {11}, YAnchor: {12}\n"
			"{15}screenXAnchor: {13}, screenYAnchor: {14}",
			dim.m_x,
			dim.m_y,
			dim.x1(),
			dim.x2(),
			dim.xc(),
			dim.y1(),
			dim.y2(),
			dim.yc(),
			dim.w(),
			dim.h(),
			dim.ar(),
			xAnchor,
			yAnchor,
			screenXAnchor,
			screenYAnchor,
			SpdLogger::newLineDec
		);
	}
};
