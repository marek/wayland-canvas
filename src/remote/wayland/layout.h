#pragma once

#include "remote/wayland/types.h"

namespace remote::wl {

// Where a picture lies in its window: the window is what the compositor
// configured, and the picture is drawn at its own density when that is the
// window's size, else scaled to fit it with its shape kept and centred.
struct Layout {
	Size window; // logical pixels
	Size content; // the picture as drawn, logical pixels
	int x = 0, y = 0; // the picture's corner in the window
	Size picture; // the picture's own size, in pixels

	// The window is bigger than the picture's drawing in one direction.
	constexpr bool bars() const { return content != window; }
	// A window point as a point of the picture, in its pixels, held inside it.
	Point to_picture(Point at) const;
	// A picture point as a window point.
	Point to_window(Point at) const;
	constexpr bool operator==(const Layout &) const = default;
};

// `picture` is in pixels at buffer scale `scale`; `configured` is the size the
// compositor gave the window, 0 in either direction for no preference.
Layout fit_picture(Size picture, int scale, Size configured);

} // namespace remote::wl
