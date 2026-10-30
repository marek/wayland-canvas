// Unit tests for src/remote/pointer_mapper.cpp: where a window's pointer lands on the remote
// screen, and the buttons and wheel steps RFB carries. Run via `meson test` (test
// 'remote-pointer').

#include <linux/input-event-codes.h>

#include <cstdint>
#include <format>
#include <source_location>
#include <string>
#include <vector>

#include "check.h"
#include "remote/pointer_mapper.h"

namespace {

using unit::check;
using namespace remote;

using Events = std::vector<RemotePointer>;

constexpr std::uint8_t left = 1 << 0;
constexpr std::uint8_t middle = 1 << 1;
constexpr std::uint8_t right = 1 << 2;
constexpr std::uint8_t wheel_up = 1 << 3;
constexpr std::uint8_t wheel_down = 1 << 4;
constexpr std::uint8_t wheel_left = 1 << 5;
constexpr std::uint8_t wheel_right = 1 << 6;

std::string show(RemotePoint at) {
	return std::format("({}, {})", at.x, at.y);
}

void expect_at(RemotePoint got, RemotePoint want,
	std::source_location where = std::source_location::current()) {
	check(got == want, std::format("got {}, expected {}", show(got), show(want)), where);
}

std::string show(const Events &events) {
	std::string text;
	for (const RemotePointer &event : events) {
		text += std::format("({}, {}, {:#x}) ", event.x, event.y, event.buttons);
	}
	return text;
}

void expect(const Events &got, const Events &want,
	std::source_location where = std::source_location::current()) {
	check(got == want, std::format("got [ {}], expected [ {}]", show(got), show(want)), where);
}

Events wheel(PointerMapper &mapper, WheelAxis axis, int steps) {
	Events events;
	mapper.wheel(axis, steps, [&](const RemotePointer &event) { events.push_back(event); });
	return events;
}

// A 1280 x 800 screen, a Retina Mac's pixels, shown whole in a window of 640 x 400 logical
// pixels: one to one at scale 2.
PointerView whole_screen_at_scale_two() {
	return {
		.content = {0, 0, 640, 400},
		.shown = {0, 0, 1280, 800},
		.screen_width = 1280,
		.screen_height = 800,
	};
}

void one_to_one_at_scale_two_doubles_each_coordinate() {
	PointerView view = whole_screen_at_scale_two();
	expect_at(to_remote(view, 0, 0), {0, 0});
	expect_at(to_remote(view, 10, 20), {20, 40});
	expect_at(to_remote(view, 320, 200), {640, 400});
	// A point inside a pixel is the pixel's.
	expect_at(to_remote(view, 320.5, 200.25), {641, 400});
	expect_at(to_remote(view, 639.75, 399.75), {1279, 799});
}

void a_cut_of_one_window_lies_where_the_window_is_on_the_screen() {
	// A window of 300 x 200 points at (100, 50) of a 2x screen.
	PointerView view{
		.content = {0, 0, 300, 200},
		.shown = {200, 100, 600, 400},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(view, 0, 0), {200, 100});
	expect_at(to_remote(view, 10, 20), {220, 140});
	expect_at(to_remote(view, 299, 199), {798, 498});
}

// The screen as one window of 800 x 800 shows it at 800 x 500 with bars 150 pixels above and below.
void a_scaled_picture_maps_through_its_content_rectangle() {
	PointerView view{
		.content = {0, 150, 800, 500},
		.shown = {0, 0, 1280, 800},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(view, 0, 150), {0, 0});
	expect_at(to_remote(view, 400, 400), {640, 400});
	expect_at(to_remote(view, 800, 650), {1279, 799});
	expect_at(to_remote(view, 100, 275), {160, 200});
}

void a_point_in_the_bars_lands_on_the_pictures_nearest_edge() {
	PointerView above_and_below{
		.content = {0, 150, 800, 500},
		.shown = {0, 0, 1280, 800},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(above_and_below, 400, 10), {640, 0});
	expect_at(to_remote(above_and_below, 400, 790), {640, 799});

	// A window 1200 wide shows the picture at its own size with bars on its sides.
	PointerView sides{
		.content = {280, 0, 640, 400},
		.shown = {0, 0, 1280, 800},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(sides, 280, 0), {0, 0});
	expect_at(to_remote(sides, 100, 200), {0, 400});
	expect_at(to_remote(sides, 1100, 200), {1279, 400});
}

void a_point_outside_the_window_is_held_inside_the_picture() {
	PointerView view = whole_screen_at_scale_two();
	expect_at(to_remote(view, -50, -50), {0, 0});
	expect_at(to_remote(view, 5000, 5000), {1279, 799});
	expect_at(to_remote(view, -1e12, 1e12), {0, 799});

	// Held inside a window's cut, not on the screen beyond it.
	PointerView cut{
		.content = {0, 0, 300, 200},
		.shown = {200, 100, 600, 400},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(cut, -10, -10), {200, 100});
	expect_at(to_remote(cut, 900, 900), {799, 499});
}

void a_cut_beyond_the_screen_is_held_inside_the_screen() {
	// A window half off the screen's right and bottom edges.
	PointerView hanging{
		.content = {0, 0, 300, 200},
		.shown = {1100, 700, 600, 400},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(hanging, 10, 10), {1120, 720});
	expect_at(to_remote(hanging, 200, 150), {1279, 799});

	// Half off the left and top edges.
	PointerView before{
		.content = {0, 0, 300, 200},
		.shown = {-200, -100, 600, 400},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(before, 10, 10), {0, 0});
	expect_at(to_remote(before, 150, 100), {100, 100});

	// A cut wholly off the screen lands on its edge.
	PointerView away{
		.content = {0, 0, 100, 100},
		.shown = {1300, -500, 200, 200},
		.screen_width = 1280,
		.screen_height = 800,
	};
	expect_at(to_remote(away, 50, 50), {1279, 0});
}

void a_view_with_nothing_in_it_maps_to_the_origin() {
	expect_at(to_remote(PointerView{}, 10, 10), {0, 0});
	PointerView no_content{.shown = {30, 40, 100, 100}, .screen_width = 1280, .screen_height = 800};
	expect_at(to_remote(no_content, 10, 10), {30, 40});
}

void motion_gives_the_pixel_and_the_buttons_held() {
	PointerMapper mapper;
	PointerView view = whole_screen_at_scale_two();
	check(mapper.motion(view, 10, 20) == RemotePointer{20, 40, 0}, "motion is the pixel, no button");
	mapper.button(BTN_LEFT, true);
	check(mapper.motion(view, 11, 21) == RemotePointer{22, 42, left}, "a drag keeps the button");
}

void buttons_are_the_rfb_mask_bits() {
	PointerMapper mapper;
	PointerView view = whole_screen_at_scale_two();
	mapper.motion(view, 10, 20);

	auto event = [&](std::uint32_t button, bool pressed) { return mapper.button(button, pressed); };
	check(event(BTN_LEFT, true) == RemotePointer{20, 40, left}, "left is bit 0, at the pointer");
	check(event(BTN_RIGHT, true) == RemotePointer{20, 40, left | right}, "right is bit 2");
	check(event(BTN_MIDDLE, true) == RemotePointer{20, 40, left | middle | right}, "middle is bit 1");
	check(event(BTN_LEFT, false) == RemotePointer{20, 40, middle | right}, "a release takes only its bit");
	check(event(BTN_RIGHT, false) == RemotePointer{20, 40, middle}, "right released");
	check(event(BTN_MIDDLE, false) == RemotePointer{20, 40, 0}, "middle released");
	// Pressing a held button again, or releasing one that is up, changes nothing.
	check(event(BTN_RIGHT, true) == RemotePointer{20, 40, right}, "right pressed");
	check(event(BTN_RIGHT, true) == RemotePointer{20, 40, right}, "right pressed again");
	check(event(BTN_LEFT, false) == RemotePointer{20, 40, right}, "left released while up");
}

void buttons_without_a_bit_send_nothing() {
	PointerMapper mapper;
	check(!mapper.button(BTN_SIDE, true), "the side button has no bit");
	check(!mapper.button(BTN_EXTRA, true), "the extra button has no bit");
	check(!mapper.button(BTN_FORWARD, false), "the forward button has no bit");
	check(!mapper.button(0, true), "no code is no button");
	check(mapper.release_buttons() == std::nullopt, "none of them was held");
}

void a_vertical_wheel_step_presses_and_releases_bit_three_or_four() {
	PointerMapper mapper;
	mapper.motion(whole_screen_at_scale_two(), 10, 20);
	expect(wheel(mapper, WheelAxis::vertical, 1), {{20, 40, wheel_down}, {20, 40, 0}});
	expect(wheel(mapper, WheelAxis::vertical, -1), {{20, 40, wheel_up}, {20, 40, 0}});
	check(wheel_up == 1 << 3 && wheel_down == 1 << 4, "the bits are 3 and 4");
}

void a_horizontal_wheel_step_presses_and_releases_bit_five_or_six() {
	PointerMapper mapper;
	mapper.motion(whole_screen_at_scale_two(), 10, 20);
	expect(wheel(mapper, WheelAxis::horizontal, 1), {{20, 40, wheel_right}, {20, 40, 0}});
	expect(wheel(mapper, WheelAxis::horizontal, -1), {{20, 40, wheel_left}, {20, 40, 0}});
	check(wheel_left == 1 << 5 && wheel_right == 1 << 6, "the bits are 5 and 6");
}

void each_wheel_step_is_a_press_and_a_release() {
	PointerMapper mapper;
	mapper.motion(whole_screen_at_scale_two(), 10, 20);
	expect(wheel(mapper, WheelAxis::vertical, 3), {
		{20, 40, wheel_down}, {20, 40, 0},
		{20, 40, wheel_down}, {20, 40, 0},
		{20, 40, wheel_down}, {20, 40, 0},
	});
	expect(wheel(mapper, WheelAxis::horizontal, -2), {
		{20, 40, wheel_left}, {20, 40, 0},
		{20, 40, wheel_left}, {20, 40, 0},
	});
	expect(wheel(mapper, WheelAxis::vertical, 0), {});
}

void wheel_steps_keep_the_buttons_held() {
	PointerMapper mapper;
	mapper.motion(whole_screen_at_scale_two(), 10, 20);
	mapper.button(BTN_LEFT, true);
	mapper.button(BTN_MIDDLE, true);
	expect(wheel(mapper, WheelAxis::vertical, 1), {
		{20, 40, left | middle | wheel_down}, {20, 40, left | middle},
	});
	expect(wheel(mapper, WheelAxis::horizontal, -1), {
		{20, 40, left | middle | wheel_left}, {20, 40, left | middle},
	});
	check(mapper.button(BTN_MIDDLE, false) == RemotePointer{20, 40, left}, "the buttons are as they were");
}

void the_wheel_turns_where_the_pointer_last_was() {
	PointerMapper mapper;
	PointerView view = whole_screen_at_scale_two();
	expect(wheel(mapper, WheelAxis::vertical, 1), {{0, 0, wheel_down}, {0, 0, 0}});
	mapper.motion(view, 100, 50);
	expect(wheel(mapper, WheelAxis::vertical, 1), {{200, 100, wheel_down}, {200, 100, 0}});
}

void the_remote_has_one_pointer_across_windows() {
	PointerMapper mapper;
	PointerView first = whole_screen_at_scale_two();
	PointerView second{
		.content = {0, 0, 300, 200},
		.shown = {200, 100, 600, 400},
		.screen_width = 1280,
		.screen_height = 800,
	};
	mapper.motion(first, 10, 20);
	mapper.button(BTN_LEFT, true);
	check(mapper.motion(second, 10, 20) == RemotePointer{220, 140, left},
		"a second window moves the same pointer, which holds its button");
}

void release_buttons_lifts_every_button_held() {
	PointerMapper mapper;
	mapper.motion(whole_screen_at_scale_two(), 10, 20);
	mapper.button(BTN_LEFT, true);
	mapper.button(BTN_RIGHT, true);
	check(mapper.release_buttons() == RemotePointer{20, 40, 0}, "both are lifted at the pointer");
	check(mapper.release_buttons() == std::nullopt, "and nothing is left to lift");
	check(mapper.button(BTN_RIGHT, true) == RemotePointer{20, 40, right}, "the pointer works again");
}

} // namespace

int main() {
	one_to_one_at_scale_two_doubles_each_coordinate();
	a_cut_of_one_window_lies_where_the_window_is_on_the_screen();
	a_scaled_picture_maps_through_its_content_rectangle();
	a_point_in_the_bars_lands_on_the_pictures_nearest_edge();
	a_point_outside_the_window_is_held_inside_the_picture();
	a_cut_beyond_the_screen_is_held_inside_the_screen();
	a_view_with_nothing_in_it_maps_to_the_origin();
	motion_gives_the_pixel_and_the_buttons_held();
	buttons_are_the_rfb_mask_bits();
	buttons_without_a_bit_send_nothing();
	a_vertical_wheel_step_presses_and_releases_bit_three_or_four();
	a_horizontal_wheel_step_presses_and_releases_bit_five_or_six();
	each_wheel_step_is_a_press_and_a_release();
	wheel_steps_keep_the_buttons_held();
	the_wheel_turns_where_the_pointer_last_was();
	the_remote_has_one_pointer_across_windows();
	release_buttons_lifts_every_button_held();
	return unit::summary();
}
