#include "screenpos.hh"
#include "graphic/window.hh"

namespace screenpos_detail {
	float virtH() { return Window::virtH(); }
}