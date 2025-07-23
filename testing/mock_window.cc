#include "graphic/window.hh"

#include <functional>
#include <memory>
#include <vector>

// Since we can't mock static methods, and refactoring to use abstract classes and interfaces is ridiculous in this situation, let's just use a stub implementation with just enough to make the tests compile.

struct SDL_Surface;
struct SDL_Window;

namespace {
	float s_width = 16.0f; // default values for use in tests
	float s_height = 9.0f; // default values for use in tests

	Shader mockShader{"dummy"};
}

void Window::start() {
	return;
}

void Window::shutdown() {
	return;
}

void Window::render(Game &game, std::function<void (void)> drawFunc) {
	return;
}

void Window::blank() {
	return;
}

void Window::initBuffers() {
	return;
}

void Window::swap() {
	return;
}

void Window::event(Uint8 const& eventID, Sint32 const& data1, Sint32 const& data2) {
	return;
}

void Window::resize() {
	return;
}

void Window::screenshot() {
	return;
}

Shader& Window::shader(std::string const& name) {
	return mockShader;
}

void Window::createShaders() {
	return;
}

void Window::resetShaders() {
	return;
}

void Window::updateColor() {
	return;
}

void updateLyricHighlight(glmath::vec4 const& fill, glmath::vec4 const& stroke, glmath::vec4 const& newFill, glmath::vec4 const& newStroke) {
	return;
}

void updateLyricHighlight(glmath::vec4 const& fill, glmath::vec4 const& stroke) {
	return;
}

void updateTransforms() {
	return;
}

float Window::screenW() {
	return s_width;
}

float Window::screenH() {
	return s_height;
}

void setWindowPosition(const Sint32& x, const Sint32& y) {
	return;
}
void setFullscreen() {
	return;
}
void view(unsigned num) {
	return;
}
void updateStereo(float separation) {
	return;
};

GLuint Window::m_ubo = 0;
GLuint Window::m_vao = 0;
GLuint Window::m_vbo = 0;
GLint Window::bufferOffsetAlignment = -1;
