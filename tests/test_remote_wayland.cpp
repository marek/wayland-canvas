// Unit tests for the pure parts of src/remote/wayland/: the picture's layout in
// its window, the gathering of scrolling into wheel steps and the damage list.
// Run via `meson test`.
#include <vector>
#include "check.h"
#include "remote/wayland/damage.h"
#include "remote/wayland/layout.h"
#include "remote/wayland/scroll.h"

using namespace remote::wl;
using namespace unit;

namespace {

void layout_at_the_pictures_own_density() {
	Layout layout = fit_picture({2560, 1600}, 2, {});
	check(layout.window == Size{1280, 800}, "no configured size: the window is the picture's");
	check(!layout.bars() && layout.x == 0 && layout.y == 0, "and has no bars");
	layout = fit_picture({2560, 1600}, 2, {1280, 800});
	check(!layout.bars(), "a configured size of the picture's own at scale 2 is drawn 1:1");
	check(layout.content == Size{1280, 800}, "at the size it was configured");
}

void layout_keeps_the_pictures_shape() {
	Layout layout = fit_picture({1280, 800}, 1, {1920, 1080});
	check(layout.window == Size{1920, 1080}, "the window is as configured");
	check(layout.content == Size{1728, 1080}, "the picture fits the height");
	check(layout.x == 96 && layout.y == 0, "and is centred between two bars");
	layout = fit_picture({1280, 800}, 1, {640, 800});
	check(layout.content == Size{640, 400}, "a narrow window fits the width");
	check(layout.x == 0 && layout.y == 200, "with a bar above and below");
	check(layout.bars(), "and says there are bars");
}

void layout_maps_points() {
	Layout layout = fit_picture({1280, 800}, 1, {1920, 1080});
	Point middle = layout.to_picture({960, 540});
	check_near(middle.x, 640, 1);
	check_near(middle.y, 400, 1);
	Point beside = layout.to_picture({10, 540});
	check_near(beside.x, 0, 0);
	Point corner = layout.to_picture({1919, 1079});
	check_near(corner.x, 1279, 0);
	check_near(corner.y, 799, 0);
	Point back = layout.to_window({640, 400});
	check_near(back.x, 960, 1);
	check_near(back.y, 540, 1);
	Layout nothing = fit_picture({}, 1, {100, 100});
	check(nothing.to_picture({5, 5}) == Point{}, "an empty picture maps every point to the origin");
}

void layout_of_an_odd_picture_rounds_up() {
	Layout layout = fit_picture({1281, 801}, 2, {});
	check(layout.window == Size{641, 401}, "an odd picture at scale 2 covers its last pixel");
}

void scroll_wheel_steps_pass_through() {
	ScrollSteps steps;
	steps.wheel(Axis::vertical, wheel_units_per_step);
	check(steps.take(Axis::vertical) == 1, "a wheel notch is one step");
	check(steps.take(Axis::vertical) == 0, "taken once");
	steps.wheel(Axis::vertical, -2 * wheel_units_per_step);
	check(steps.take(Axis::vertical) == -2, "two notches the other way are two steps back");
	steps.wheel(Axis::horizontal, wheel_units_per_step / 2);
	check(steps.take(Axis::horizontal) == 0, "half a notch is no step yet");
	steps.wheel(Axis::horizontal, wheel_units_per_step / 2);
	check(steps.take(Axis::horizontal) == 1, "and with the other half it is");
}

void scroll_finger_travel_is_gathered() {
	ScrollSteps steps;
	steps.finger(Axis::vertical, scroll_step_distance * 0.4);
	check(steps.take(Axis::vertical) == 0, "a short finger travel is no step");
	steps.finger(Axis::vertical, scroll_step_distance * 0.4);
	check(steps.take(Axis::vertical) == 0, "nor is a second");
	steps.finger(Axis::vertical, scroll_step_distance * 0.4);
	check(steps.take(Axis::vertical) == 1, "together they are one, with the rest kept");
	steps.finger(Axis::vertical, scroll_step_distance * 0.8);
	check(steps.take(Axis::vertical) == 1, "and the kept 0.2 and the next 0.8 are another");
	steps.finger(Axis::vertical, -scroll_step_distance * 2.5);
	check(steps.take(Axis::vertical) == -2, "travel the other way is steps back");
	steps.stop(Axis::vertical);
	steps.finger(Axis::vertical, scroll_step_distance * 0.6);
	check(steps.take(Axis::vertical) == 0, "the travel short of a step is dropped when the fingers lift");
	check(steps.take(Axis::horizontal) == 0, "the other axis gathers on its own");
}

void damage_is_clipped_and_bounded() {
	Damage damage;
	Size bounds{100, 50};
	damage.add(Rect{-10, -10, 20, 20}, bounds);
	check(damage.rects().size() == 1 && damage.rects()[0] == Rect{0, 0, 10, 10},
		"a rectangle is clipped to the picture");
	damage.add(Rect{200, 0, 10, 10}, bounds);
	damage.add(Rect{5, 5, 0, 10}, bounds);
	check(damage.rects().size() == 1, "one outside the picture, and an empty one, add nothing");
	damage.add_all(bounds);
	check(damage.rects().size() == 1 && damage.rects()[0] == Rect{0, 0, 100, 50},
		"all of it is one rectangle");
	damage.clear();
	for (int i = 0; i <= static_cast<int>(Damage::max_rects) + 4; i++) {
		damage.add(Rect{i, i, 1, 1}, bounds);
	}
	check(damage.rects().size() < Damage::max_rects, "a stream of small updates collapses");
	Rect all = damage.rects()[0];
	check(all.x == 0 && all.y == 0 && all.width >= static_cast<int>(Damage::max_rects),
		"into a box that holds each of them");
}

} // namespace

int main() {
	layout_at_the_pictures_own_density();
	layout_keeps_the_pictures_shape();
	layout_maps_points();
	layout_of_an_odd_picture_rounds_up();
	scroll_wheel_steps_pass_through();
	scroll_finger_travel_is_gathered();
	damage_is_clipped_and_bounded();
	return summary();
}
