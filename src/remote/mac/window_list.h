#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

// What the Mac's window-list script prints (docs/intents/apps/remote-desktops.md, A Mac): one JSON
// line each time its displays or windows change, read into values. Nothing here links wlroots.
namespace remote::mac {

// The most windows a list may hold: a list with more is refused.
inline constexpr std::size_t max_windows = 512;
// The most displays a list may hold: a list with more is refused.
inline constexpr std::size_t max_displays = 16;
// The farthest a position or a size may reach, in points, either way: a list with more is
// refused, so no sum of them in the cutting overflows.
inline constexpr double max_extent = 1e6;
// The densest a display may be: a list with a display beyond it is refused.
inline constexpr double max_display_scale = 16;

// A rectangle in points in the Mac's global space: the origin is the main display's top left and
// y grows downward.
struct Rect {
	double x = 0;
	double y = 0;
	double width = 0;
	double height = 0;

	double right() const { return x + width; }
	double bottom() const { return y + height; }
	bool empty() const { return width <= 0 || height <= 0; }

	// Shares an area with `other`; rectangles that only touch do not.
	bool intersects(const Rect &other) const {
		return !empty() && !other.empty() && x < other.right() && other.x < right()
			&& y < other.bottom() && other.y < bottom();
	}

	// The smallest rectangle holding both.
	Rect united(const Rect &other) const {
		const double left = std::min(x, other.x);
		const double top = std::min(y, other.y);
		return {left, top, std::max(right(), other.right()) - left,
			std::max(bottom(), other.bottom()) - top};
	}

	bool operator==(const Rect &) const = default;
};

// The levels `CGWindowListCopyWindowInfo` gives a window, as the test Mac measured them.
namespace layer {

inline constexpr int normal = 0;
// The menu bar's strip, owned by the Window Server.
inline constexpr int menu_bar = 24;
// A menu bar status item, one app each.
inline constexpr int status_item = 25;
// An open menu, a window of its app.
inline constexpr int popup_menu = 101;
// What a locked Mac covers its screen with: loginwindow's window over each display, its
// 30000 x 30000 window, and the Window Server's shield over both.
inline constexpr int login_window = 2000;
inline constexpr int login_backdrop = 2001;
inline constexpr int shield = 2147483646;
// Not measured: 200 is kCGHelpWindowLevel, the level help tags are documented to use. A
// measurement with the pointer driven over RFB, which opens one, is owed.
inline constexpr int tooltip = 200;

} // namespace layer

struct Display {
	// Its place in the Mac's list of screens, counted from 1.
	int id = 0;
	Rect bounds;
	// The backing scale factor: 2 on a Retina display.
	double scale = 1;
	// The display with the menu bar, whose top left is the global origin.
	bool main = false;
};

struct Window {
	std::int64_t id = 0;
	int pid = 0;
	std::string app;
	// The app's bundle identifier; empty for a process that is no application.
	std::string bundle;
	// Empty when the Mac gives none.
	std::string title;
	Rect bounds;
	int layer = layer::normal;
	// On the Mac's on-screen list. A window minimized to the Dock, of a hidden app or on another
	// Space is not, and the list gives it after every on-screen window.
	bool onscreen = true;
};

struct WindowList {
	std::vector<Display> displays;
	// Every on-screen window front to back, then the off-screen ones.
	std::vector<Window> windows;
	// The screen is locked, or at the login window.
	bool locked = false;
};

struct Refused {
	std::string reason;
};

// Reads one line of the script's output. A line that is not JSON, lacks a member or holds one of
// the wrong kind, lists a window or a display twice, or holds more than `max_windows` windows or
// `max_displays` displays is refused with the first thing wrong and yields nothing, so a list is
// never half-applied. A window's `onscreen` is the one member that may be left out: it then says
// true.
std::expected<WindowList, Refused> parse_window_list(std::string_view line);

} // namespace remote::mac
