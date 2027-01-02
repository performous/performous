#include "screen.hh"

#include "configuration.hh"
#include "graphic/dimensions.hh"

void Screen::applyBackgroundFit(Dimensions& dim) {
	dim.middle().center();
	if (config["graphic/background_fit"].ui() == 1) {
		dim.fitOutside();
	} else {
		dim.fitInside();
	}
}
