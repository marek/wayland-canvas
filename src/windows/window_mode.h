#pragma once

// What a window is showing as; one at a time. `normal` is the window's own
// box, any other fills an area the compositor picks (windows/placement.cpp).
enum class WindowMode {
	normal,
	maximized, // the output's usable area, the title bar kept
	fullscreen, // the whole output, no decorations
};
