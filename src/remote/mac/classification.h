#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "remote/mac/window_list.h"

// Which of the Mac's windows become windows on the canvas, which open as popups, and which are
// left out (docs/intents/apps/remote-desktops.md, Windows one by one). It reads one parsed
// line and does no I/O.
namespace remote::mac {

// A menu or a tooltip, shown as a popup of the window it opens from.
struct Popup {
	// Its index in WindowList::windows.
	std::size_t window = 0;
	// The id of the window it opens from: one of Classification::windows, or the menu bar's.
	std::int64_t parent = 0;
};

// The menu bar of the main display as a window of its own: the strip its menu bar window and
// its status items cover.
struct MenuBar {
	// The id of the menu bar window, which stands for the strip in Popup::parent.
	std::int64_t id = 0;
	Rect bounds;
};

struct Classification {
	// The screen is locked: nothing is a window and the screen shows as one window.
	bool locked = false;
	// The windows that become windows, as indexes in WindowList::windows, front to back.
	std::vector<std::size_t> windows;
	// Absent when the main display has no menu bar window on screen.
	std::optional<MenuBar> menu_bar;
	// Front to back.
	std::vector<Popup> popups;
};

// - A window here: layer 0 with an area, owned by neither the Dock nor the Window Server.
// - A popup: a menu (layer 101) or a tooltip, of its app's frontmost window here. An app with
//   no window here has opened it from the menu bar, so the menu bar is its parent; with no menu
//   bar either, or owned by the Dock or the Window Server, it is left out.
// - The menu bar: the layer 24 windows and the layer 25 status items on the main display.
// - Left out: everything else, the Dock, the desktop and the lock screen's layers among it.
Classification classify(const WindowList &list);

} // namespace remote::mac
