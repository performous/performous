#include "size.hh"
#include <cmath>

Size::Size(float width, float height)
: width(width), height(height) {
}

Size Size::operator*(float f) const {
	return {std::ceil(width) * f, std::ceil(height) * f};
}

Size Size::operator/(float d) const {
	return {std::ceil(width) / d, std::ceil(height) / d};
}

float Size::getWidth() const {
	return width;
}

float Size::getHeight() const {
	return height;
}



