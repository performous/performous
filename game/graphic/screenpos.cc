#include "screenpos.hh"
#include "window.hh"

namespace screenpos_detail {
	float virtH() { return Window::virtH(); }
}