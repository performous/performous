#pragma once

#include "shader_manager.hh"

#include "glmath.hh"
#include "glshader.hh"
#include "glutil.hh"

#include <SDL_events.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>

struct SDL_Surface;
struct SDL_Window;
class FBO;
class Game;

/// handles the window
class Window {
	enum class Stereo3dType {RedCyan = 0, GreenMagenta = 1, OverUnder = 2};

  public:
	Window();
	~Window();

	void start();
	void shutdown();

	void render(Game &game, std::function<void (void)> drawFunc);
	/// clears window
	void blank();
	/// Initialize VAO and VBO.
	void initBuffers();
	/// swaps buffers
	void swap();
	/// Handle window events
	void event(Uint8 const& eventID, Sint32 const& data1, Sint32 const& data2);
	/// Resize window (contents) / toggle full screen according to config. Returns true if resized.
	void resize();
	/// take a screenshot
	void screenshot();

	/// Return reference to Uniform Buffer Object.
	static GLuint const& UBO() { return Window::m_ubo; }
	/// Return reference to Vertex Array Object.
	GLuint const& VAO() const { return Window::m_vao; }
	/// Return reference to Vertex Buffer Object.
	GLuint const& VBO() const { return Window::m_vbo; }
	FBO& getFBO();

	/// Store value of GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT.
	static GLint bufferOffsetAlignment;

	/// Construct a new shader or return an existing one by name
	Shader& shader(std::string const& name);
	/// Compiles and links all shaders.
	void createShaders();
	void resetShaders();
	void updateColor();
	void updateLyricHighlight(glm::vec4 const& fill, glm::vec4 const& stroke, glm::vec4 const& newFill, glm::vec4 const& newStroke);
	/// Disable lyric recolouring: core.frag recolours texels matching origFill/origStroke, and no texel can match a negative colour (issue #723)
	void clearLyricHighlight();
	void updateTransforms();

	static float screenW();
	static float screenH();

	static float logicalW();
	static float logicalH();
	
	/// AR-adjust for horizontal and vertical coordinates.
	static float virtH() { return screenH() / screenW(); }
	/// Return true if rendering and window sizes aren't the same.
	static bool isHiDPI();
	/// Return scaling between rendering and window size.
	static float hiDPIScale();

  private:
	void setWindowPosition(const Sint32& x, const Sint32& y);
	void setFullscreen();
	/// Setup everything for drawing a view.
	/// @param num 0 = no stereo, 1 = left eye, 2 = right eye
	void view(unsigned num);
	void updateStereo(float separation);

	struct SDLSystem {
		SDLSystem();
		~SDLSystem();
	};

	const GLuint vertPos = 0;
	const GLuint vertTexCoord = 1;
	const GLuint vertNormal = 2;
	const GLuint vertColor = 3;
	bool m_fullscreen = false;
	bool m_needResize = true;
	static GLuint m_ubo;
	static GLuint m_vao;
	static GLuint m_vbo;
	glutil::stereo3dParams m_stereoUniforms;
	glutil::shaderMatrices m_matrixUniforms;
	glutil::lyricColorUniforms m_lyricColorUniforms;
	std::unique_ptr<FBO> m_fbo;
	int m_windowX = 0;
	int m_windowY = 0;

	// Careful, Shaders depends on SDL_Window, thus m_shaders need to be
	// destroyed before screen (and thus be creater after)
	// Keep the sequence of following members

	std::unique_ptr<SDLSystem> m_system;
	static std::unique_ptr<SDL_Window, void (*)(SDL_Window*)> screen;
	std::unique_ptr<std::remove_pointer_t<SDL_GLContext> /* SDL_GLContext is a void* */, void (*)(SDL_GLContext)> glContext;
	std::unique_ptr<ShaderManager> m_shaderManager;
	static float s_width;
	static float s_height;
	static std::atomic<float> s_hiDPIScale;
};
