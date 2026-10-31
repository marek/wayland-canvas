#pragma once

#include <cstdint>
#include <span>
#include "remote/wayland/display.h"
#include "remote/wayland/events.h"
#include "remote/wayland/layout.h"
#include "remote/wayland/picture.h"
#include "remote/wayland/protocol.h"
#include "remote/wayland/surface_route.h"
#include "remote/wayland/types.h"
#include "remote/wayland/window.h"

namespace remote::wl {

// An xdg popup of a window, or of another popup, showing one picture: a menu
// or a tooltip. The popup opens with its corner at `at` in the parent's
// coordinates, where the compositor leaves it, and
// holds the pointer and keyboard grab of `grab_serial`, the serial of the
// press that opened it; a serial of 0 takes no grab, as a tooltip has none.
// The compositor ends a grab by calling `done`, after which the popup is to
// be destroyed.
//
// The popup maps once the compositor has placed it. `events` is called from
// the main loop and may destroy the popup.
class Popup {
public:
	Popup(Display &display, const Window &parent, Point at, const Image &image, int scale,
		PopupEvents &events, std::uint32_t grab_serial);
	Popup(Display &display, const Popup &parent, Point at, const Image &image, int scale,
		PopupEvents &events, std::uint32_t grab_serial);
	~Popup();
	Popup(const Popup &) = delete;
	Popup &operator=(const Popup &) = delete;

	// As `Window::show`. A picture of another size than the popup was opened
	// with is scaled to it, keeping its shape.
	bool show(const Image &image, int scale, std::span<const Rect> damage);

	// Where the picture lies in the popup now.
	const Layout &layout() const { return layout_; }
	// Where the compositor put the popup in its parent, once it has.
	const Rect &placed() const { return placed_; }

	// What a popup of this popup hangs on.
	xdg_surface *xdg() const { return xdg_.get(); }

private:
	Popup(Display &display, xdg_surface *parent, Point at, const Image &image, int scale,
		PopupEvents &events, std::uint32_t grab_serial);

	static const xdg_surface_listener surface_listener;
	static const xdg_popup_listener popup_listener;

	void configure_surface(std::uint32_t serial);
	void present();

	PopupEvents &events_;
	SurfacePtr surface_;
	ViewportPtr viewport_;
	SurfaceRoute route_;
	Picture picture_;
	XdgSurfacePtr xdg_;
	PopupPtr popup_;

	Rect pending_;
	Rect placed_;
	bool configured_ = false;
	Layout layout_;
	Size applied_size_;
};

} // namespace remote::wl
