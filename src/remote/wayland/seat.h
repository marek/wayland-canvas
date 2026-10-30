#pragma once

#include <cstdint>
#include <memory>
#include "remote/wayland/cursor_image.h"
#include "remote/wayland/events.h"
#include "remote/wayland/keyboard.h"
#include "remote/wayland/pointer.h"
#include "remote/wayland/protocol.h"

namespace remote::wl {

struct Globals;

// The display's seat: a pointer and a keyboard as the compositor offers them.
class Seat {
public:
	Seat(const Globals &globals, DisplayEvents &events);

	void forget(const SurfaceRoute *route);
	void set_cursor(const Cursor &cursor);
	// Called when a batch of events has been dispatched.
	void batch_done();

	// The serial of the latest event that can start something: a grab, a selection.
	std::uint32_t last_serial() const { return serial_; }
	void note_serial(std::uint32_t serial) { serial_ = serial; }

private:
	static const wl_seat_listener listener;

	void capabilities(std::uint32_t capabilities);

	wl_seat *seat_;
	DisplayEvents &events_;
	CursorImage cursor_;
	std::unique_ptr<Pointer> pointer_;
	std::unique_ptr<Keyboard> keyboard_;
	std::uint32_t serial_ = 0;
};

} // namespace remote::wl
