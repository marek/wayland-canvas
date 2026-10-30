#pragma once

#include <cstdint>
#include "remote/wayland/cursor_image.h"
#include "remote/wayland/protocol.h"
#include "remote/wayland/scroll.h"
#include "remote/wayland/surface_route.h"

namespace remote::wl {

class Seat;

// The seat's pointer: its events are told to the window or popup under it in
// that window's own coordinates, and its image is the display's cursor.
class Pointer {
public:
	Pointer(Seat &seat, wl_pointer *pointer, CursorImage &cursor);

	void forget(const SurfaceRoute *route);
	// A window's surfaces are one place to the caller: a leave that an enter on
	// another surface of the same window follows is not told. Called when a
	// batch of events has been dispatched.
	void batch_done();
	// The cursor image changed: the pointer is given it again when it is over a surface.
	void cursor_changed();

private:
	static const wl_pointer_listener listener;

	void enter(std::uint32_t serial, wl_surface *surface, wl_fixed_t x, wl_fixed_t y);
	void leave(wl_surface *surface);
	void motion(wl_fixed_t x, wl_fixed_t y);
	void button(std::uint32_t serial, std::uint32_t button, std::uint32_t state);
	void axis(std::uint32_t axis, wl_fixed_t value);
	void axis_units(std::uint32_t axis, int units);
	void axis_stop(std::uint32_t axis);
	void frame();
	void tell_leave();
	Point at(wl_fixed_t x, wl_fixed_t y) const;

	Seat &seat_;
	PointerPtr pointer_;
	CursorImage &cursor_;
	SurfaceRoute *focus_ = nullptr;
	SurfaceEvents *entered_ = nullptr; // what the caller has been told holds the pointer
	SurfaceEvents *left_ = nullptr; // left by the compositor, not yet told
	std::uint32_t enter_serial_ = 0;

	ScrollSteps scroll_;
	// What the frame being received holds, per axis.
	double finger_[2] = {0, 0}; // continuous travel, in logical pixels
	bool stepped_[2] = {false, false}; // a wheel's steps came, which stand for the travel
	bool stopped_[2] = {false, false}; // the fingers left
};

} // namespace remote::wl
