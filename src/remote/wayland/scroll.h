#pragma once

#include "remote/wayland/types.h"

namespace remote::wl {

// The finger travel, in logical pixels, that one wheel step stands for: the
// distance libinput counts for one notch of a wheel.
inline constexpr double scroll_step_distance = 15.0;

// A wheel notch is 120 of the units a high-resolution wheel reports.
inline constexpr int wheel_units_per_step = 120;

// Gathers what a pointer reports on its axes into whole wheel steps, positive
// down and to the right. Remainders stay for the next frame.
class ScrollSteps {
public:
	// A wheel's turn, in 120ths of a notch.
	void wheel(Axis axis, int units) { wheel_[index(axis)] += units; }
	// Finger travel on a touchpad, in logical pixels.
	void finger(Axis axis, double distance) { finger_[index(axis)] += distance; }
	// The fingers left the touchpad: the travel short of a step is dropped.
	void stop(Axis axis) { finger_[index(axis)] = 0; }
	// The whole steps gathered on `axis`, which are then no longer gathered.
	int take(Axis axis);

private:
	static constexpr int index(Axis axis) { return axis == Axis::vertical ? 0 : 1; }

	double finger_[2] = {0, 0};
	int wheel_[2] = {0, 0};
};

} // namespace remote::wl
