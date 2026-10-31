// Unit tests for src/remote/popup_place.cpp: where a popup of the Mac opens in what it hangs on,
// from the places the Mac gave both. Run via `meson test` (test 'remote-popup-place').

#include <vector>

#include "check.h"
#include "remote/popup_place.h"
#include "remote/wayland/layout.h"

namespace {

using unit::check;
using namespace remote;

WindowImage image(int x, int y, int width, int height, int scale) {
	WindowImage made;
	made.area = {x, y, width, height};
	made.scale = scale;
	return made;
}

void a_popup_opens_at_its_corner_in_its_parent() {
	const wl::Layout parent = wl::fit_picture({600, 400}, 2, {});
	const PopupPlace place = popup_place(parent, {100, 80, 600, 400}, image(160, 200, 120, 90, 2));
	check(place.at == wl::Point{30, 60}, "the corner is the difference in pixels over the scale");
	check(place.size == wl::Size{120, 90} && place.scale == 2, "the picture is its own size and scale");
}

void a_popup_hanging_over_its_parent_has_a_negative_corner() {
	const wl::Layout parent = wl::fit_picture({200, 100}, 1, {});
	const PopupPlace place = popup_place(parent, {50, 40, 200, 100}, image(30, 20, 40, 40, 1));
	check(place.at == wl::Point{-20, -20}, "a menu above and left of its window opens there");
}

void a_parent_drawn_scaled_moves_the_popup_with_its_picture() {
	// 400 x 200 pixels at scale 1 in a window of 200 x 200: the picture is half size, centred
	const wl::Layout parent = wl::fit_picture({400, 200}, 1, {200, 200});
	check(parent.x == 0 && parent.y == 50 && parent.content == wl::Size{200, 100}, "the picture is centred");
	const PopupPlace place = popup_place(parent, {0, 0, 400, 200}, image(100, 40, 60, 60, 1));
	check(place.at == wl::Point{50, 70}, "the corner is in the picture's scaled place, below the bar");
}

void a_corner_between_pixels_is_rounded_not_cut() {
	const wl::Layout parent = wl::fit_picture({400, 200}, 1, {300, 150});
	const PopupPlace place = popup_place(parent, {0, 0, 400, 200}, image(101, 51, 10, 10, 1));
	// 101 * 300 / 400 = 75.75 and 51 * 300 / 400 = 38.25
	check(place.at == wl::Point{76, 38}, "to the nearest logical pixel");
}

void places_compare_by_corner_size_and_scale() {
	const wl::Layout parent = wl::fit_picture({600, 400}, 2, {});
	const PopupPlace one = popup_place(parent, {0, 0, 600, 400}, image(40, 40, 60, 60, 2));
	check(one == popup_place(parent, {0, 0, 600, 400}, image(40, 40, 60, 60, 2)), "the same is the same");
	check(!(one == popup_place(parent, {0, 0, 600, 400}, image(42, 40, 60, 60, 2))), "a moved popup is another");
	check(!(one == popup_place(parent, {0, 0, 600, 400}, image(40, 40, 62, 60, 2))), "a resized popup is another");
	check(!(one == popup_place(parent, {0, 0, 600, 400}, image(40, 40, 60, 60, 1))), "and so is one at another scale");
}

} // namespace

int main() {
	a_popup_opens_at_its_corner_in_its_parent();
	a_popup_hanging_over_its_parent_has_a_negative_corner();
	a_parent_drawn_scaled_moves_the_popup_with_its_picture();
	a_corner_between_pixels_is_rounded_not_cut();
	places_compare_by_corner_size_and_scale();
	return unit::summary();
}
