#include "remote/wayland/seat.h"
#include "remote/wayland/display.h"

namespace remote::wl {

const wl_seat_listener Seat::listener = {
	.capabilities = [](void *data, wl_seat *, std::uint32_t capabilities) {
		static_cast<Seat *>(data)->capabilities(capabilities);
	},
	.name = [](void *, wl_seat *, const char *) {},
};

Seat::Seat(const Globals &globals, DisplayEvents &events) :
	seat_(globals.seat), events_(events), cursor_(globals.compositor, globals.shm) {
	wl_seat_add_listener(seat_, &listener, this);
}

void Seat::capabilities(std::uint32_t capabilities) {
	bool has_pointer = (capabilities & WL_SEAT_CAPABILITY_POINTER) != 0;
	bool has_keyboard = (capabilities & WL_SEAT_CAPABILITY_KEYBOARD) != 0;
	if (has_pointer && pointer_ == nullptr) {
		pointer_ = std::make_unique<Pointer>(*this, wl_seat_get_pointer(seat_), cursor_);
	}
	if (!has_pointer) {
		pointer_.reset();
	}
	if (has_keyboard && keyboard_ == nullptr) {
		keyboard_ = std::make_unique<Keyboard>(*this, wl_seat_get_keyboard(seat_), events_);
	}
	if (!has_keyboard) {
		keyboard_.reset();
	}
}

void Seat::forget(const SurfaceRoute *route) {
	if (pointer_ != nullptr) {
		pointer_->forget(route);
	}
	if (keyboard_ != nullptr) {
		keyboard_->forget(route);
	}
}

void Seat::set_cursor(const Cursor &cursor) {
	cursor_.set(cursor);
	if (pointer_ != nullptr) {
		pointer_->cursor_changed();
	}
}

void Seat::batch_done() {
	if (pointer_ != nullptr) {
		pointer_->batch_done();
	}
}

} // namespace remote::wl
