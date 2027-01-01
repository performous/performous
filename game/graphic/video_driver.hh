#pragma once

#include "glmath.hh"

float getSeparation();

/// Performs a GL transform for displaying background image at far distance
glm::mat4 farTransform();

namespace Global {
	inline auto projection = glm::mat4(1.0f);
	inline auto modelview = glm::mat4(1.0f);
	inline auto color = glm::mat4(1.0f);
}

namespace Constant {
	// Windows has ancient macros defining `far` and `near`, hence the change of name.
	const float farDistance = 110.0f; // How far away can things be seen
	const float nearDistance = 0.1f; // This determines the near clipping distance (must be > 0)
	const float z0 = 1.5f; // This determines FOV: the value is your distance from the monitor (the unit being the width of the Performous window)
}


