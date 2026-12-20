#pragma once

#include "glmath.hh"

float getSeparation();

/// Performs a GL transform for displaying background image at far distance
glm::mat4 farTransform();

namespace Global {
	extern glm::mat4 projection;
	extern glm::mat4 modelview;
	extern glm::mat4 color;
}

namespace Constant {
	// Windows has ancient macros defining `far` and `near`, hence the change of name.
	const float farDistance = 110.0f; // How far away can things be seen
	const float nearDistance = 0.1f; // This determines the near clipping distance (must be > 0)
	const float z0 = 1.5f; // This determines FOV: the value is your distance from the monitor (the unit being the width of the Performous window)
}


