#pragma once

// The stand-in Mac's cursor (remote-standins/mac.py), as a scenario finds it in a shot taken with the
// pointer drawn in: a 12 x 19 arrow, black outline and white fill, whose tip is the hot spot.

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>
#include "harness/image.h"

namespace harness {

inline constexpr std::string_view standin_arrow[] = {
	"X           ",
	"XX          ",
	"X.X         ",
	"X..X        ",
	"X...X       ",
	"X....X      ",
	"X.....X     ",
	"X......X    ",
	"X.......X   ",
	"X........X  ",
	"X.....XXXXX ",
	"X..X..X     ",
	"X.X X..X    ",
	"XX  X..X    ",
	"X    X..X   ",
	"     X..X   ",
	"      X..X  ",
	"      X..X  ",
	"       XX   ",
};

// How many of the arrow's drawn pixels are not what the arrow draws when its tip is at pixel
// (`x`, `y`) of `screen`; the pixels it leaves clear are not looked at.
inline int standin_arrow_off(const Image &screen, int x, int y) {
	int off = 0;
	for (std::size_t row = 0; row < std::size(standin_arrow); row++) {
		for (std::size_t column = 0; column < standin_arrow[row].size(); column++) {
			const char ink = standin_arrow[row][column];
			if (ink == ' ') {
				continue;
			}
			const int at_x = x + static_cast<int>(column), at_y = y + static_cast<int>(row);
			if (at_x < 0 || at_y < 0 || at_x >= screen.width() || at_y >= screen.height()) {
				off++;
				continue;
			}
			off += (screen.pixel(at_x, at_y) & 0xffffff) != (ink == 'X' ? 0x000000u : 0xffffffu);
		}
	}
	return off;
}

// The same for the best place within a pixel of (`x`, `y`).
inline int standin_arrow_off_near(const Image &screen, int x, int y) {
	int best = standin_arrow_off(screen, x, y);
	for (int dy = -1; dy <= 1; dy++) {
		for (int dx = -1; dx <= 1; dx++) {
			if ((dx != 0 || dy != 0) && x + dx >= 0 && y + dy >= 0) {
				best = std::min(best, standin_arrow_off(screen, x + dx, y + dy));
			}
		}
	}
	return best;
}

} // namespace harness
