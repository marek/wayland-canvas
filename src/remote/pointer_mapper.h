#pragma once

#include <cstdint>
#include <functional>
#include <optional>

// Where the pointer lands on the remote screen and which buttons it holds
// (docs/intents/apps/remote-desktops.md): a window's pointer events become the pointer events
// RFB carries. Nothing here links wlroots.
namespace remote {

// A rectangle of whole pixels.
struct PixelArea {
	int x = 0, y = 0, width = 0, height = 0;

	constexpr bool empty() const { return width <= 0 || height <= 0; }
	constexpr bool operator==(const PixelArea &) const = default;
};

// What a window shows of the remote screen and where it draws it. Both rectangles are read from
// the window's own layout each time a point is mapped, so no copy of them can go stale. The
// picture is scaled to the content in both directions by the same factor, give or take the
// rounding of the content's size, which this keeps.
struct PointerView {
	// Where the picture lies in the window, in logical pixels: the window itself, or the
	// part of it inside the letterbox bars.
	PixelArea content;
	// The part of the remote screen the picture shows, in remote pixels: the screen, or the cut of
	// one remote window. `shown` over `content` is the factor: 2 for a window of a 2x screen at
	// 1:1, less where the window shrinks the picture.
	PixelArea shown;
	// The remote screen's size in pixels.
	int screen_width = 0, screen_height = 0;
};

// A pixel of the remote screen.
struct RemotePoint {
	int x = 0, y = 0;

	constexpr bool operator==(const RemotePoint &) const = default;
};

// The remote pixel under the window point (x, y), in logical pixels: a point outside the content
// (in the bars, or past the window while a button is held) lands on the nearest pixel of `shown`,
// and `shown` is held inside the screen.
RemotePoint to_remote(const PointerView &view, double x, double y);

// One pointer event for the machine: the pixel and the buttons held, bit 0 left, 1 middle, 2
// right, 3 and 4 wheel up and down, 5 and 6 wheel left and right.
struct RemotePointer {
	int x = 0, y = 0;
	std::uint8_t buttons = 0;

	constexpr bool operator==(const RemotePointer &) const = default;
};

enum class WheelAxis { vertical, horizontal };

// The remote has one pointer: its place and the buttons down are held here, across the session's
// windows.
class PointerMapper {
public:
	using Emit = std::function_ref<void(const RemotePointer &)>;

	// The pointer moved to the window point (x, y) of a window that shows `view`.
	RemotePointer motion(const PointerView &view, double x, double y);

	// A button (a linux code: BTN_LEFT, BTN_RIGHT, BTN_MIDDLE) went down or up where the pointer
	// is; null for a button the remote has no bit for.
	std::optional<RemotePointer> button(std::uint32_t button, bool pressed);

	// `steps` wheel steps on `axis`, positive down and to the right: each is the wheel's bit pressed
	// and released, with the buttons held kept.
	void wheel(WheelAxis axis, int steps, Emit emit);

	// Lifts every button held, for when the window that had them goes; null when none is held.
	std::optional<RemotePointer> release_buttons();

private:
	RemotePointer state() const { return {.x = x_, .y = y_, .buttons = buttons_}; }

	int x_ = 0, y_ = 0;
	std::uint8_t buttons_ = 0;
};

} // namespace remote
