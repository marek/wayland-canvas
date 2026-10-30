// The picture the remote window client draws and the remotewindow scenario
// checks pixel by pixel: four colours by quadrant, cut by one-pixel white
// lines every `remote_grid` pixels, which a picture drawn at the wrong density
// or filtered shows at once. 0xRRGGBB.
#pragma once

#include <cstdint>

inline constexpr int remote_grid = 40;
inline constexpr std::uint32_t remote_damage_colour = 0xff00ff;

inline std::uint32_t remote_pattern(int x, int y, int width, int height) {
	if (x % remote_grid == 0 || y % remote_grid == 0) {
		return 0xffffff;
	}
	bool right = x >= width / 2, below = y >= height / 2;
	if (!right) {
		return below ? 0x33cc66 : 0x3366cc;
	}
	return below ? 0x9933cc : 0xcc6633;
}
