#include "mock_window.hh"

#include "graphic/window.hh"
#include "util.hh"

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

// Since we can't mock static methods, and refactoring to use abstract classes and interfaces is ridiculous in this situation, let's just use a stub implementation with just enough to make the tests compile.

struct SDL_Surface;
struct SDL_Window;

namespace {
	Shader mockShader{"dummy"};
	float g_mockWidth = 1280.0f;
	float g_mockHeight = 720.0f;
	float g_mockHiDPIScale = 1.0f;
}

void Window::start() {
	return;
}

void Window::shutdown() {
	return;
}

void Window::render(Game& /*game*/, std::function<void (void)> /*drawFunc*/) {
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

void Window::event(Uint8 const& /*eventID*/, Sint32 const& /*data1*/, Sint32 const& /*data2*/) {
	return;
}

void Window::resize() {
	return;
}

void Window::screenshot() {
	return;
}

Shader& Window::shader(std::string const& /*name*/) {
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

void Window::updateLyricHighlight(glm::vec4 const& /*fill*/, glm::vec4 const& /*stroke*/, glm::vec4 const& /*newFill*/, glm::vec4 const& /*newStroke*/) {
	return;
}

void Window::clearLyricHighlight() {
	return;
}

void Window::updateTransforms() {
	return;
}

float Window::screenW() {
	return g_mockWidth;
}

float Window::screenH() {
	return g_mockHeight;
}

float Window::logicalW() {
	return screenW() / hiDPIScale();
}

float Window::logicalH() {
	return screenH() / hiDPIScale();
}

bool Window::isHiDPI() {
	return !almostEqual(hiDPIScale(), 1.0f);
}

float Window::hiDPIScale() {
	return g_mockHiDPIScale;
}

void Window::setWindowPosition(const Sint32& /*x*/, const Sint32& /*y*/) {
	return;
}

void Window::setFullscreen() {
	return;
}

void Window::view(unsigned /*num*/) {
	return;
}

void Window::updateStereo(float /*separation*/) {
	return;
}

GLuint Window::m_ubo = 0;
GLuint Window::m_vao = 0;
GLuint Window::m_vbo = 0;
GLint Window::bufferOffsetAlignment = -1;

float Window::s_width = 1280.0f;
float Window::s_height = 720.0f;
std::atomic<float> Window::s_hiDPIScale{1.0f};

ScopedMockWindow::ScopedMockWindow(float width, float height, float hiDPIScale)
: m_prevWidth(g_mockWidth), m_prevHeight(g_mockHeight), m_prevHiDPIScale(g_mockHiDPIScale) {
	g_mockWidth = width;
	g_mockHeight = height;
	g_mockHiDPIScale = hiDPIScale;
}

ScopedMockWindow::~ScopedMockWindow() {
	g_mockWidth = m_prevWidth;
	g_mockHeight = m_prevHeight;
	g_mockHiDPIScale = m_prevHiDPIScale;
}
