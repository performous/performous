#pragma once

#include "glmath.hh"

struct Color;
class Window;

struct ColorTrans {
	ColorTrans(Window&, Color const& c);
	ColorTrans(Window&, glm::mat4 const& mat);
	~ColorTrans();

  private:
	Window& m_window;
	glm::mat4 m_old;
};
