#include "remote/wayland/scroll.h"

namespace remote::wl {

int ScrollSteps::take(Axis axis) {
	double &finger = finger_[index(axis)];
	int &wheel = wheel_[index(axis)];
	int from_fingers = static_cast<int>(finger / scroll_step_distance);
	finger -= from_fingers * scroll_step_distance;
	int from_wheel = wheel / wheel_units_per_step;
	wheel -= from_wheel * wheel_units_per_step;
	return from_fingers + from_wheel;
}

} // namespace remote::wl
