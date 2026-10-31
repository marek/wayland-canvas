#pragma once

#include "remote/pointer_mapper.h"
#include "remote/wayland/layout.h"
#include "remote/wayland/types.h"
#include "remote/window_cut.h"

namespace remote {

// Where a popup opens: its corner in its parent, in the parent's logical pixels, and the picture it
// shows, in pixels at `scale`. The compositor cannot move or size an open popup, so a popup whose
// place changes is made again.
struct PopupPlace {
	wl::Point at;
	wl::Size size;
	int scale = 1;

	constexpr bool operator==(const PopupPlace &) const = default;
};

// Where the Mac put `popup`, relative to a parent whose picture lies at `parent` on the Mac's screen
// and is drawn as `layout` says. A parent the compositor sized otherwise than its picture moves the
// popup with its picture.
PopupPlace popup_place(const wl::Layout &layout, const PixelArea &parent, const WindowImage &popup);

} // namespace remote
