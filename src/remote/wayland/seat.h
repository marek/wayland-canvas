#pragma once

#include <chrono>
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
	// The surface that has the keyboard; null when none of the display's has it.
	wl_surface *keyboard_surface() const { return keyboard_ != nullptr ? keyboard_->focused_surface() : nullptr; }
	void set_cursor(const Cursor &cursor);
	// Called when a batch of events has been dispatched.
	void batch_done();

	// The serial of the latest event that can start something: a grab, a selection.
	std::uint32_t last_serial() const { return serial_; }
	void note_serial(std::uint32_t serial) { serial_ = serial; }
	// The serial of the latest pointer button press, when it came within `within` of now; else 0.
	std::uint32_t recent_press_serial(std::chrono::milliseconds within) const {
		return std::chrono::steady_clock::now() - press_time_ <= within ? press_serial_ : 0;
	}
	void note_press(std::uint32_t serial) {
		press_serial_ = serial;
		press_time_ = std::chrono::steady_clock::now();
	}

private:
	static const wl_seat_listener listener;

	void capabilities(std::uint32_t capabilities);

	wl_seat *seat_;
	DisplayEvents &events_;
	CursorImage cursor_;
	std::unique_ptr<Pointer> pointer_;
	std::unique_ptr<Keyboard> keyboard_;
	std::uint32_t serial_ = 0;
	std::uint32_t press_serial_ = 0;
	std::chrono::steady_clock::time_point press_time_;
};

} // namespace remote::wl
