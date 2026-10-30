#include "remote/pointer_mapper.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>

namespace remote {

namespace {

constexpr int left_bit = 0;
constexpr int middle_bit = 1;
constexpr int right_bit = 2;
constexpr int wheel_up_bit = 3;
constexpr int wheel_down_bit = 4;
constexpr int wheel_left_bit = 5;
constexpr int wheel_right_bit = 6;

std::optional<int> button_bit(std::uint32_t button) {
	switch (button) {
	case BTN_LEFT:
		return left_bit;
	case BTN_MIDDLE:
		return middle_bit;
	case BTN_RIGHT:
		return right_bit;
	default:
		return std::nullopt;
	}
}

// The remote pixel of window coordinate `at` along one axis, held inside `shown`, and then inside
// the screen, whatever the cut's place.
int pixel_on_axis(double at, int content_start, int content_size, int shown_start, int shown_size,
		int screen_size) {
	double pixel = shown_start;
	if (content_size > 0 && shown_size > 0) {
		pixel = shown_start + (at - content_start) * shown_size / content_size;
		pixel = std::clamp(std::floor(pixel), static_cast<double>(shown_start),
			shown_start + shown_size - 1.0);
	}
	return static_cast<int>(std::clamp(pixel, 0.0, std::max(screen_size - 1.0, 0.0)));
}

} // namespace

RemotePoint to_remote(const PointerView &view, double x, double y) {
	return {
		.x = pixel_on_axis(x, view.content.x, view.content.width, view.shown.x, view.shown.width,
			view.screen_width),
		.y = pixel_on_axis(y, view.content.y, view.content.height, view.shown.y, view.shown.height,
			view.screen_height),
	};
}

RemotePointer PointerMapper::motion(const PointerView &view, double x, double y) {
	RemotePoint at = to_remote(view, x, y);
	x_ = at.x;
	y_ = at.y;
	return state();
}

std::optional<RemotePointer> PointerMapper::button(std::uint32_t button, bool pressed) {
	std::optional<int> bit = button_bit(button);
	if (!bit) {
		return std::nullopt;
	}
	auto mask = static_cast<std::uint8_t>(1u << *bit);
	buttons_ = static_cast<std::uint8_t>(pressed ? buttons_ | mask : buttons_ & ~mask);
	return state();
}

void PointerMapper::wheel(WheelAxis axis, int steps, Emit emit) {
	if (steps == 0) {
		return;
	}
	bool forward = steps > 0;
	int bit = axis == WheelAxis::vertical ? (forward ? wheel_down_bit : wheel_up_bit)
		: (forward ? wheel_right_bit : wheel_left_bit);
	RemotePointer pressed = state();
	pressed.buttons |= static_cast<std::uint8_t>(1u << bit);
	// The magnitude as an unsigned, which has one for the most negative int too.
	unsigned count = forward ? static_cast<unsigned>(steps) : 0u - static_cast<unsigned>(steps);
	for (; count > 0; count--) {
		emit(pressed);
		emit(state());
	}
}

std::optional<RemotePointer> PointerMapper::release_buttons() {
	if (buttons_ == 0) {
		return std::nullopt;
	}
	buttons_ = 0;
	return state();
}

} // namespace remote
