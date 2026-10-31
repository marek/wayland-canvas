#include "remote/wayland/pointer.h"
#include "remote/wayland/seat.h"

namespace remote::wl {

namespace {

Axis axis_of(std::uint32_t axis) {
	return axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL ? Axis::horizontal : Axis::vertical;
}

int index_of(std::uint32_t axis) {
	return axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL ? 1 : 0;
}

} // namespace

const wl_pointer_listener Pointer::listener = {
	.enter = [](void *data, wl_pointer *, std::uint32_t serial, wl_surface *surface,
				wl_fixed_t x, wl_fixed_t y) {
		static_cast<Pointer *>(data)->enter(serial, surface, x, y);
	},
	.leave = [](void *data, wl_pointer *, std::uint32_t, wl_surface *surface) {
		static_cast<Pointer *>(data)->leave(surface);
	},
	.motion = [](void *data, wl_pointer *, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
		static_cast<Pointer *>(data)->motion(x, y);
	},
	.button = [](void *data, wl_pointer *, std::uint32_t serial, std::uint32_t,
				 std::uint32_t button, std::uint32_t state) {
		static_cast<Pointer *>(data)->button(serial, button, state);
	},
	.axis = [](void *data, wl_pointer *, std::uint32_t, std::uint32_t axis, wl_fixed_t value) {
		static_cast<Pointer *>(data)->axis(axis, value);
	},
	.frame = [](void *data, wl_pointer *) {
		static_cast<Pointer *>(data)->frame();
	},
	.axis_source = [](void *, wl_pointer *, std::uint32_t) {},
	.axis_stop = [](void *data, wl_pointer *, std::uint32_t, std::uint32_t axis) {
		static_cast<Pointer *>(data)->axis_stop(axis);
	},
	.axis_discrete = [](void *data, wl_pointer *, std::uint32_t axis, std::int32_t discrete) {
		static_cast<Pointer *>(data)->axis_units(axis, discrete * wheel_units_per_step);
	},
	.axis_value120 = [](void *data, wl_pointer *, std::uint32_t axis, std::int32_t value120) {
		static_cast<Pointer *>(data)->axis_units(axis, value120);
	},
	.axis_relative_direction = [](void *, wl_pointer *, std::uint32_t, std::uint32_t) {},
	.warp = [](void *, wl_pointer *, wl_fixed_t, wl_fixed_t) {},
};

Pointer::Pointer(Seat &seat, wl_pointer *pointer, CursorImage &cursor) :
	seat_(seat), pointer_(pointer), cursor_(cursor) {
	wl_pointer_add_listener(pointer, &listener, this);
}

Point Pointer::at(wl_fixed_t x, wl_fixed_t y) const {
	return {wl_fixed_to_double(x) + focus_->offset.x, wl_fixed_to_double(y) + focus_->offset.y};
}

// The surface is gone, which the compositor does not tell: what holds the pointer there lets go.
void Pointer::forget(const SurfaceRoute *route) {
	if (focus_ == route) {
		focus_ = nullptr;
	}
	SurfaceEvents *events = &route->events();
	if (left_ == events) {
		left_ = nullptr;
	}
	if (entered_ != events) {
		return;
	}
	entered_ = nullptr;
	events->pointer_leave();
}

void Pointer::batch_done() {
	tell_leave();
}

void Pointer::cursor_changed() {
	if (focus_ != nullptr) {
		cursor_.apply(pointer_.get(), enter_serial_);
	}
}

void Pointer::tell_leave() {
	if (left_ == nullptr) {
		return;
	}
	SurfaceEvents *events = left_;
	left_ = nullptr;
	entered_ = nullptr;
	events->pointer_leave();
}

void Pointer::enter(std::uint32_t serial, wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
	seat_.note_serial(serial);
	focus_ = SurfaceRoute::of(surface);
	if (focus_ == nullptr) {
		return;
	}
	enter_serial_ = serial;
	if (cursor_.chosen()) {
		cursor_.apply(pointer_.get(), serial);
	}
	SurfaceEvents &events = focus_->events();
	Point where = at(x, y);
	if (left_ == &events) {
		left_ = nullptr;
		events.pointer_motion(where);
		return;
	}
	tell_leave();
	entered_ = &events;
	events.pointer_enter(where);
}

void Pointer::leave(wl_surface *surface) {
	SurfaceRoute *route = SurfaceRoute::of(surface);
	if (route == nullptr) {
		return;
	}
	if (focus_ == route) {
		focus_ = nullptr;
	}
	tell_leave();
	if (entered_ == &route->events()) {
		left_ = entered_;
	}
}

void Pointer::motion(wl_fixed_t x, wl_fixed_t y) {
	if (focus_ != nullptr) {
		focus_->events().pointer_motion(at(x, y));
	}
}

void Pointer::button(std::uint32_t serial, std::uint32_t button, std::uint32_t state) {
	seat_.note_serial(serial);
	if (state == WL_POINTER_BUTTON_STATE_PRESSED) {
		seat_.note_press(serial);
	}
	if (focus_ != nullptr) {
		focus_->events().pointer_button(button, state == WL_POINTER_BUTTON_STATE_PRESSED, serial);
	}
}

void Pointer::axis(std::uint32_t axis, wl_fixed_t value) {
	finger_[index_of(axis)] += wl_fixed_to_double(value);
}

void Pointer::axis_units(std::uint32_t axis, int units) {
	scroll_.wheel(axis_of(axis), units);
	stepped_[index_of(axis)] = true;
}

void Pointer::axis_stop(std::uint32_t axis) {
	stopped_[index_of(axis)] = true;
}

void Pointer::frame() {
	for (std::uint32_t axis : {WL_POINTER_AXIS_VERTICAL_SCROLL, WL_POINTER_AXIS_HORIZONTAL_SCROLL}) {
		int i = index_of(axis);
		// A wheel reports its notches and also the distance they stand for: only one counts.
		if (!stepped_[i]) {
			scroll_.finger(axis_of(axis), finger_[i]);
		}
		int steps = scroll_.take(axis_of(axis));
		if (stopped_[i]) {
			scroll_.stop(axis_of(axis));
		}
		finger_[i] = 0;
		stepped_[i] = false;
		stopped_[i] = false;
		if (steps != 0 && focus_ != nullptr) {
			focus_->events().scroll(axis_of(axis), steps);
		}
	}
}

} // namespace remote::wl
