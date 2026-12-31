#pragma once

#include "graphic/dimensions.hh"
#include "graphic/glutil.hh"
#include "graphic/glshader.hh"
#include "image.hh"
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

class Window;

/// texture coordinates
struct TexCoords {
	float x1; ///< left
	float y1; ///< top
	float x2; ///< right
	float y2; ///< bottom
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
	void draw(Window&, Dimensions const& dim, TexCoords const& tex, glm::mat3 const& matrix) const;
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
	va.texCoord(tex.x1, tex.y1).vertex(dim.x1(), dim.y1());
	va.texCoord(tex.x2, tex.y1).vertex(dim.x2(), dim.y1());
	va.texCoord(tex.x1, tex.y2).vertex(dim.x1(), dim.y2());
	va.texCoord(tex.x2, tex.y2).vertex(dim.x2(), dim.y2());

	va.draw();
}

template <GLenum Type> void OpenGLTexture<Type>::draw(Window& window, Dimensions const& dim, TexCoords const& tex, glm::mat3 const& matrix) const {
	glutil::GLErrorChecker glerror("OpenGLTexture::draw()");
	glutil::VertexArray va;

	UseTexture texture(window, *this);
	glerror.check("texture");

	// The texture wraps over at the edges (repeat)
	const bool repeating = tex.outOfBounds();
	glTexParameteri(type(), GL_TEXTURE_WRAP_S, repeating ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glTexParameteri(type(), GL_TEXTURE_WRAP_T, repeating ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	glerror.check("repeat mode");

	auto const v0 = matrix * glmath::vec3(dim.x1(), dim.y1(), 1.0f);
	auto const v1 = matrix * glmath::vec3(dim.x2(), dim.y1(), 1.0f);
	auto const v2 = matrix * glmath::vec3(dim.x1(), dim.y2(), 1.0f);
	auto const v3 = matrix * glmath::vec3(dim.x2(), dim.y2(), 1.0f);

	va.texCoord(tex.x1, tex.y1).vertex(v0);
	va.texCoord(tex.x2, tex.y1).vertex(v1);
	va.texCoord(tex.x1, tex.y2).vertex(v2);
	va.texCoord(tex.x2, tex.y2).vertex(v3);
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
	bool empty() const { return m_width * m_height == 0.f; } ///< Test if texture has no image data (still loading or failed)
	bool loading() const { return m_loadTicket != 0; } ///< Test if an asynchronous load is still in progress
	/// draws texture
	void draw(Window&) const;
	void draw(Window&, glm::mat3 const&) const;
	using OpenGLTexture<GL_TEXTURE_2D>::draw;
	/// loads texture into buffer
	void load(Bitmap const& bitmap);
	float width() const { return m_width; }
	float height() const { return m_height; }
private:
	float m_width = 0.f;
	float m_height = 0.f;
	float m_renderScale = 1.f;
	bool m_premultiplied = true;
	std::string _file;
	TextureLoader::Ticket m_loadTicket = 0;  ///< The TextureLoader job loading this texture's file (0 if none)
};
