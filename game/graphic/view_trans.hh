#pragma once

#include "../screenpos.hh"
#include "glmath.hh"

class Window;

class ViewTrans {
  public:
	/// Apply a translation on top of current viewport translation
	ViewTrans(Window&, glm::mat4 const& m);
	/// Apply a subviewport with different perspective projection
	ViewTrans(Window&, XScreenPos offsetX = XScreenPos(0.0f), YScreenPos offsetY = YScreenPos(0.0f), float frac = 1.0f);
	~ViewTrans();

 private:
	Window& m_window;
	glm::mat4 m_old;
};
