#pragma once

#include <cstdint>
#include <span>

struct xkb_state;

namespace remote::wl {

struct Point {
	double x = 0, y = 0;
	constexpr bool operator==(const Point &) const = default;
};

struct Size {
	int width = 0, height = 0;
	constexpr bool operator==(const Size &) const = default;
};

struct Rect {
	int x = 0, y = 0, width = 0, height = 0;
	constexpr bool empty() const { return width <= 0 || height <= 0; }
	constexpr bool operator==(const Rect &) const = default;
};

// XRGB8888 pixels in memory, 0x00RRGGBB: a window's whole picture, which may
// lie inside a bigger one (the remote screen) whose rows are `stride` pixels
// apart.
struct Image {
	const std::uint32_t *pixels = nullptr;
	int width = 0, height = 0;
	int stride = 0; // pixels per row; 0 is `width`
	constexpr int row() const { return stride > 0 ? stride : width; }
};

// What a toplevel is: one the remote drew the frame of, or the remote's
// screen as one window.
enum class Role {
	remote_drawn, // negotiates no decoration: the remote's own frame is its only one
	screen, // asks for the compositor's title bar
};

// What the compositor says of a toplevel. A size of 0 leaves the choice to
// the client.
struct Configure {
	Size size;
	bool fullscreen = false;
	bool maximized = false;
	bool activated = false;
};

enum class Axis { vertical, horizontal };

struct Modifiers {
	bool shift = false, ctrl = false, alt = false, logo = false;
	bool caps_lock = false, num_lock = false;
	constexpr bool operator==(const Modifiers &) const = default;
};

struct Key {
	std::uint32_t code = 0; // the linux key code
	std::uint32_t xkb_code = 0; // `code` + 8: the keycode xkbcommon takes
	std::uint32_t keysym = 0; // what the key types with the modifiers held; a release reports its press's
	bool pressed = false;
	Modifiers modifiers; // as of the key's arrival: its own effect on them follows
	// The keyboard's xkb state as the compositor's wl_keyboard.modifiers events
	// left it when the key arrived: the key's own effect is not in it, nor is
	// any modifiers event sent after it. Valid for the call that gets the key.
	xkb_state *state = nullptr;
	std::uint32_t serial = 0;
};

// The pointer's image over the client's surfaces. `argb` is ARGB8888 with
// premultiplied alpha, width * height pixels; a hotspot is in image pixels and
// `scale` is the image's density. A cursor of no size hides the pointer.
struct Cursor {
	int width = 0, height = 0;
	int hot_x = 0, hot_y = 0;
	int scale = 1;
	std::span<const std::uint32_t> argb;
};

// A window's icon in one size: `size` x `size` pixels of premultiplied ARGB8888
// at density `scale`.
struct Icon {
	int size = 0;
	int scale = 1;
	std::span<const std::uint32_t> argb;
};

} // namespace remote::wl
