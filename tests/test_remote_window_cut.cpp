// Unit tests for src/remote/window_cut.cpp: each remote window's own image, cut out of the screen at
// its bounds times its display's scale, with the damage that shows in it. Run via `meson test`
// (test 'remote-window-cut').

#include <chrono>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "remote/mac/classification.h"
#include "remote/mac/window_list.h"
#include "remote/pixel_regions.h"
#include "remote/window_cut.h"

namespace {

using unit::check;
using namespace remote;

using Points = std::set<std::pair<int, int>>;

constexpr std::uint32_t before = 0x111111;
constexpr std::uint32_t under = 0x222222;
constexpr std::uint32_t redrawn = 0x333333;
constexpr std::uint32_t raised = 0x444444;
constexpr std::uint32_t lowered = 0x555555;

// The main display is 200 x 100 points, so its screen is 400 x 200 pixels at scale 2.
constexpr double display_width = 200;
constexpr double display_height = 100;

mac::Display display(double x, double y, double scale, bool main, int id = 1) {
	return {id, {x, y, display_width, display_height}, scale, main};
}

mac::Window window(std::int64_t id, int pid, mac::Rect bounds, int layer = mac::layer::normal,
	std::string app = "App") {
	mac::Window made;
	made.id = id;
	made.pid = pid;
	made.app = std::move(app);
	made.bundle = "com.example." + std::to_string(pid);
	made.bounds = bounds;
	made.layer = layer;
	return made;
}

mac::WindowList list_of(std::vector<mac::Window> windows, std::vector<mac::Display> displays = {display(0, 0, 2, true)}) {
	mac::WindowList list;
	list.displays = std::move(displays);
	list.windows = std::move(windows);
	return list;
}

rfb::Framebuffer screen_of(int width, int height, std::uint32_t colour) {
	rfb::Framebuffer screen;
	screen.width = width;
	screen.height = height;
	screen.pixels.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), colour);
	return screen;
}

void fill(rfb::Framebuffer &screen, const PixelArea &area, std::uint32_t colour) {
	for (int y = area.y; y < area.y + area.height; y++) {
		for (int x = area.x; x < area.x + area.width; x++) {
			screen.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(screen.width) + static_cast<std::size_t>(x)] = colour;
		}
	}
}

// A screen whose every pixel tells where it is.
rfb::Framebuffer addressed_screen(int width = 400, int height = 200) {
	rfb::Framebuffer screen = screen_of(width, height, 0);
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			screen.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] =
				static_cast<std::uint32_t>(y << 12 | x);
		}
	}
	return screen;
}

std::uint32_t pixel(const rfb::Framebuffer &screen, int x, int y) {
	return screen.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(screen.width) + static_cast<std::size_t>(x)];
}

std::uint32_t pixel(const WindowImage &image, int x, int y) {
	return image.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.area.width) + static_cast<std::size_t>(x)];
}

Points points(const std::vector<PixelArea> &areas) {
	Points covered;
	for (const PixelArea &area : areas) {
		for (int y = area.y; y < area.y + area.height; y++) {
			for (int x = area.x; x < area.x + area.width; x++) {
				covered.emplace(x, y);
			}
		}
	}
	return covered;
}

Points points(const PixelArea &area) {
	return points(std::vector<PixelArea>{area});
}

Points minus(const Points &a, const Points &b) {
	Points left;
	for (const auto &point : a) {
		if (!b.contains(point)) {
			left.insert(point);
		}
	}
	return left;
}

Points shifted(const Points &a, int dx, int dy) {
	Points moved_points;
	for (const auto &[x, y] : a) {
		moved_points.emplace(x + dx, y + dy);
	}
	return moved_points;
}

Points intersection(const Points &a, const Points &b) {
	return minus(a, minus(a, b));
}

// The moment of the next call; a test moves it with `later`.
Instant now = Instant{} + std::chrono::hours(1);

void later(std::chrono::milliseconds by) {
	now += by;
}

std::vector<WindowChange> arrange(WindowCut &cut, const mac::WindowList &list, const rfb::Framebuffer &screen) {
	return cut.arrange(list, mac::classify(list), screen, now);
}

std::vector<WindowChange> update(WindowCut &cut, const rfb::Framebuffer &screen, const std::vector<rfb::Rect> &damage) {
	return cut.update(screen, damage, now);
}

const WindowChange *change_of(const std::vector<WindowChange> &changes, std::int64_t window) {
	for (const WindowChange &change : changes) {
		if (change.window == window) {
			return &change;
		}
	}
	return nullptr;
}

bool whole_image_is(const WindowImage &image, std::uint32_t colour) {
	for (const std::uint32_t value : image.pixels) {
		if (value != colour) {
			return false;
		}
	}
	return true;
}

bool image_is_whole(const WindowCut &cut, std::int64_t window) {
	const WindowImage *image = cut.image(window);
	return image != nullptr
		&& image->pixels.size() == static_cast<std::size_t>(image->area.width) * static_cast<std::size_t>(image->area.height);
}

void a_window_is_cut_at_its_bounds_times_the_scale() {
	WindowCut cut;
	const rfb::Framebuffer screen = addressed_screen();
	const auto changes = arrange(cut, list_of({window(10, 1, {10, 5, 60, 40})}), screen);
	check(changes.size() == 1 && changes[0].window == 10 && changes[0].fresh, "one new image");
	check(changes.size() == 1 && changes[0].damage == std::vector<PixelArea>{{0, 0, 120, 80}}, "shown whole");
	const WindowImage *image = cut.image(10);
	check(image != nullptr && image->area == PixelArea(20, 10, 120, 80), "bounds times 2, in the screen's pixels");
	check(image != nullptr && image->scale == 2, "drawn at the display's scale");
	check(image != nullptr && image->screen_width == screen.width && image->screen_height == screen.height,
		"and says the size of the screen it lies in");
	check(image_is_whole(cut, 10), "the pixels are the image's size");
	if (image == nullptr || !image_is_whole(cut, 10)) {
		return;
	}
	check(pixel(*image, 0, 0) == pixel(screen, 20, 10), "the top left is the screen's");
	check(pixel(*image, 119, 79) == pixel(screen, 139, 89), "the bottom right is the screen's");
	check(pixel(*image, 33, 21) == pixel(screen, 53, 31), "a pixel in between is");
	check(cut.image(99) == nullptr, "a window that is not listed has none");
}

void a_display_origin_is_the_screens_top_left() {
	WindowCut cut;
	const rfb::Framebuffer screen = addressed_screen();
	arrange(cut, list_of({window(10, 1, {-90, -45, 60, 40})}, {display(-100, -50, 2, true)}), screen);
	const WindowImage *image = cut.image(10);
	check(image != nullptr && image->area == PixelArea(20, 10, 120, 80), "offset by the display's origin");
	if (image != nullptr && image_is_whole(cut, 10)) {
		check(pixel(*image, 5, 5) == pixel(screen, 25, 15), "its pixels are from there");
	}
}

void a_scale_one_display_is_cut_at_scale_one() {
	WindowCut cut;
	const rfb::Framebuffer screen = addressed_screen(200, 100);
	arrange(cut, list_of({window(10, 1, {10, 5, 60, 40})}, {display(0, 0, 1, true)}), screen);
	const WindowImage *image = cut.image(10);
	check(image != nullptr && image->area == PixelArea(10, 5, 60, 40) && image->scale == 1,
		"points are pixels at scale 1");
}

// The scale of the main display's 200 x 100 points in a screen of `width` x `height` pixels, or the
// reason there is none.
std::string scale_in(int width, int height, std::vector<mac::Display> displays = {display(0, 0, 2, true)}) {
	const auto scale = picture_scale(list_of({}, std::move(displays)), screen_of(width, height, 0));
	return scale.has_value() ? std::to_string(*scale) : scale.error();
}

void the_scale_is_the_pictures_size_over_the_displays() {
	check(scale_in(400, 200) == "2", "a picture twice the display's size is at scale 2");
	check(scale_in(200, 100) == "1", "one the display's size is at scale 1");
	check(scale_in(600, 300) == "3", "three times, at 3");
	check(scale_in(3200, 1600) == "16", "the densest display there is, at 16");
	check(scale_in(200, 100, {display(0, 0, 2, true)}) == "1",
		"a picture in points for a display that says it is 2x is at scale 1: what the display says is not read");
	check(scale_in(400, 200, {display(0, 0, 1, true)}) == "2",
		"and one in pixels for a display that says it is 1x is at scale 2");
	check(scale_in(400, 200, {display(0, 0, 1, false, 1), display(200, 0, 2, true, 2)}) == "2",
		"the main display's size is the one that counts");
}

void the_picture_may_be_a_pixel_off() {
	check(scale_in(401, 200) == "2" && scale_in(399, 200) == "2", "a pixel more or fewer across is the same scale");
	check(scale_in(400, 201) == "2" && scale_in(400, 199) == "2", "and down");
	check(scale_in(402, 200).starts_with("its main display of 200 x 100 points is not the screen's 402 x 200 pixels"),
		"two pixels across is no scale of it");
	check(scale_in(400, 202).starts_with("its main display of 200 x 100 points is not the screen's 400 x 202 pixels"),
		"nor two down");
}

void a_picture_that_holds_two_displays_is_no_scale_of_the_main_one() {
	const std::vector<mac::Display> beside{display(0, 0, 2, true, 1), display(200, 0, 2, false, 2)};
	const std::vector<mac::Display> below{display(0, 0, 2, true, 1), display(0, 100, 2, false, 2)};
	check(scale_in(800, 200, beside) == "its main display of 200 x 100 points is not the screen's 800 x 200 pixels at any whole scale",
		"two displays side by side: the picture is wider than the main one by more than a scale");
	check(scale_in(400, 400, below).starts_with("its main display of 200 x 100 points is not the screen's 400 x 400 pixels"),
		"two stacked");
	check(scale_in(400, 200, beside) == "2", "the picture of the main display alone is its scale, whatever else the list holds");
}

void a_picture_no_scale_of_the_display_is_refused() {
	check(scale_in(100, 50).starts_with("its main display"), "a picture smaller than the display");
	check(scale_in(8192, 4320).starts_with("its main display"), "one more than 16 times it");
	check(scale_in(3600, 1800).starts_with("its main display"), "one 18 times it");
	check(scale_in(0, 0).starts_with("its main display"), "one with no size");
	check(scale_in(400, 200, {}) == "it lists no display", "a list with no display has no scale");
	check(scale_in(400, 200, {display(0, 0, 2, false)}) == "it lists no display",
		"nor one whose displays are none the main one");
	const mac::Display empty{1, {0, 0, 0, 0}, 2, true};
	check(scale_in(400, 200, {empty}).starts_with("its main display"), "nor a display with no area, which nothing divides by");
	const mac::Display vast{1, {0, 0, 1e6, 1e6}, 2, true};
	check(scale_in(400, 200, {vast}).starts_with("its main display"), "nor a display of a million points");
}

// The screen holds the main display in points, as a Mac that sends them would: the display says 2x.
void a_screen_in_points_is_cut_in_points() {
	WindowCut cut;
	const rfb::Framebuffer screen = addressed_screen(200, 100);
	arrange(cut, list_of({window(10, 1, {10, 5, 60, 40})}, {display(0, 0, 2, true)}), screen);
	const WindowImage *image = cut.image(10);
	check(image != nullptr && image->area == PixelArea(10, 5, 60, 40) && image->scale == 1,
		"a window is cut at its bounds, at scale 1, whatever its display says");
	if (image != nullptr && image_is_whole(cut, 10)) {
		check(pixel(*image, 0, 0) == pixel(screen, 10, 5), "from the pixels at its bounds");
	}
}

void a_screen_that_holds_two_displays_cuts_nothing() {
	WindowCut cut;
	const std::vector<mac::Display> beside{display(0, 0, 2, true, 1), display(200, 0, 2, false, 2)};
	const auto changes = arrange(cut, list_of({window(10, 1, {10, 5, 60, 40}), window(11, 2, {210, 5, 60, 40})}, beside),
		addressed_screen(800, 200));
	check(changes.empty() && cut.image(10) == nullptr && cut.image(11) == nullptr,
		"no window is cut from a picture that is not the main display's");
}

void a_window_off_the_main_display_is_left_out() {
	WindowCut cut;
	const rfb::Framebuffer screen = addressed_screen();
	const std::vector<mac::Display> displays{display(0, 0, 2, true, 1), display(200, 0, 1, false, 2)};
	const auto changes = arrange(cut, list_of({
		window(1, 1, {250, 10, 50, 50}),
		window(2, 2, {-50, 10, 30, 30}),
		window(3, 3, {10, 10, 30, 30}),
	}, displays), screen);
	check(cut.image(1) == nullptr, "a window wholly on a display to the right has no image");
	check(cut.image(2) == nullptr, "nor one wholly to the left of the main display");
	check(cut.image(3) != nullptr, "a window on the main display does");
	check(changes.size() == 1 && changes[0].window == 3, "and only it began");
}

void a_window_straddling_the_main_display_is_cut_to_the_part_on_it() {
	WindowCut cut;
	const rfb::Framebuffer screen = addressed_screen();
	const std::vector<mac::Display> displays{display(0, 0, 2, true, 1), display(200, 0, 1, false, 2)};
	const auto changes = arrange(cut, list_of({window(1, 1, {180, 10, 40, 40}), window(2, 2, {-10, 60, 40, 20})}, displays), screen);
	const WindowImage *right = cut.image(1);
	check(right != nullptr && right->area == PixelArea(360, 20, 40, 80), "the part on the main display");
	check(change_of(changes, 1) != nullptr && change_of(changes, 1)->damage == std::vector<PixelArea>{{0, 0, 40, 80}},
		"shown at the part's size");
	if (right != nullptr && image_is_whole(cut, 1)) {
		check(pixel(*right, 0, 0) == pixel(screen, 360, 20) && pixel(*right, 39, 79) == pixel(screen, 399, 99),
			"its pixels are the screen's there");
	}
	const WindowImage *left = cut.image(2);
	check(left != nullptr && left->area == PixelArea(0, 120, 60, 40), "a window over the left edge is cut the same way");
}

void a_list_without_a_main_display_cuts_nothing() {
	WindowCut cut;
	const auto changes = arrange(cut, list_of({window(1, 1, {10, 10, 30, 30})}, {display(0, 0, 2, false)}), addressed_screen());
	check(changes.empty() && cut.image(1) == nullptr, "no main display, no picture to cut from");
}

// Two windows, the one in front over a corner of the other: B is {0,0,200,160} pixels and A
// {40,20,80,60} inside it.
const mac::Rect behind_box{0, 0, 100, 80};
const mac::Rect front_box{20, 10, 40, 30};
const PixelArea behind_area{0, 0, 200, 160};
const PixelArea front_area{40, 20, 80, 60};

mac::WindowList a_over_b() {
	return list_of({window(1, 1, front_box), window(2, 2, behind_box)});
}

mac::WindowList b_over_a() {
	return list_of({window(2, 2, behind_box), window(1, 1, front_box)});
}

void a_covered_part_keeps_its_last_pixels() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before), "the window starts from the screen");

	rfb::Framebuffer screen = screen_of(400, 200, before);
	fill(screen, front_area, under);
	const auto changes = arrange(cut, a_over_b(), screen);
	check(changes.size() == 1 && changes[0].window == 1, "only the window that appeared began");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before),
		"the window it covers is left as it was, A's pixels are not copied into it");
	check(cut.image(1) != nullptr && whole_image_is(*cut.image(1), under), "A is cut from where it is");

	screen = screen_of(400, 200, redrawn);
	const auto drawn = update(cut, screen, {{0, 0, 400, 200}});
	const WindowChange *b = change_of(drawn, 2);
	const WindowChange *a = change_of(drawn, 1);
	check(b != nullptr && !b->fresh, "B changed, not afresh");
	check(a != nullptr && !a->fresh, "A changed, not afresh");
	check(b != nullptr && points(b->damage) == minus(points(behind_area), points(front_area)),
		"B's damage is what shows of it");
	check(a != nullptr && points(a->damage) == points(PixelArea{0, 0, 80, 60}), "A's is the whole of it");
	if (!image_is_whole(cut, 2) || !image_is_whole(cut, 1)) {
		return;
	}
	const WindowImage &image = *cut.image(2);
	check(pixel(image, 10, 10) == redrawn, "B shows the new pixels where nothing covers it");
	check(pixel(image, 50, 30) == before, "and keeps the old ones under A");
	check(pixel(image, 40, 20) == before && pixel(image, 119, 79) == before, "to the pixel, at the corners");
	check(pixel(image, 39, 20) == redrawn && pixel(image, 120, 79) == redrawn && pixel(image, 40, 19) == redrawn
			&& pixel(image, 80, 80) == redrawn, "and just outside them");
	check(whole_image_is(*cut.image(1), redrawn), "A is whole");
}

void damage_is_clipped_to_what_shows() {
	WindowCut cut;
	rfb::Framebuffer screen = screen_of(400, 200, before);
	arrange(cut, a_over_b(), screen);
	screen = screen_of(400, 200, redrawn);
	const PixelArea damage{30, 10, 100, 60};
	const auto changes = update(cut, screen, {{damage.x, damage.y, damage.width, damage.height}});
	const WindowChange *b = change_of(changes, 2);
	const WindowChange *a = change_of(changes, 1);
	check(b != nullptr && points(b->damage) == minus(intersection(points(damage), points(behind_area)), points(front_area)),
		"B's damage is the rectangle less what covers B, in B's pixels");
	check(a != nullptr && points(a->damage) == shifted(intersection(points(damage), points(front_area)), -front_area.x, -front_area.y),
		"A's is the rectangle's part on A, in A's pixels");

	const auto none = update(cut, screen, {{300, 150, 50, 30}});
	check(none.empty(), "damage on no window changes none");
	check(update(cut, screen, {}).empty(), "no damage changes none");

	const auto several = update(cut, screen, {{0, 0, 10, 10}, {5, 5, 10, 10}});
	const WindowChange *overlapping = change_of(several, 2);
	check(overlapping != nullptr && points(overlapping->damage) == points(std::vector<PixelArea>{{0, 0, 10, 10}, {5, 5, 10, 10}}),
		"overlapping damage is reported once");
}

void a_window_raised_and_lowered() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	rfb::Framebuffer screen = screen_of(400, 200, before);
	fill(screen, front_area, under);
	arrange(cut, a_over_b(), screen);

	// B comes to the front on the Mac
	const auto stacked = arrange(cut, b_over_a(), screen);
	check(stacked.empty(), "a list that only restacks copies nothing and changes no window");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before),
		"B shows what it last showed until the Mac sends its pixels");
	check(cut.image(1) != nullptr && whole_image_is(*cut.image(1), under), "and A keeps its own");

	screen = screen_of(400, 200, raised);
	const auto drawn = update(cut, screen, {{0, 0, 200, 160}});
	const WindowChange *b = change_of(drawn, 2);
	check(b != nullptr && points(b->damage) == points(behind_area), "the update shows B whole, and reports it whole");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), raised), "B has the new pixels where A was");
	check(change_of(drawn, 1) == nullptr, "A, now covered all over, reports nothing");
	check(cut.image(1) != nullptr && whole_image_is(*cut.image(1), under), "and keeps what it last showed");

	// and back, long after: the pixels A hid are no longer taken back
	later(2 * list_lag);
	check(arrange(cut, a_over_b(), screen).empty(), "lowering B changes no window either");
	screen = screen_of(400, 200, lowered);
	const auto again = update(cut, screen, {{40, 20, 80, 60}});
	check(change_of(again, 2) == nullptr, "damage under A reaches B no more");
	const WindowChange *a = change_of(again, 1);
	check(a != nullptr && points(a->damage) == points(PixelArea{0, 0, 80, 60}), "A shows it");
	check(cut.image(1) != nullptr && whole_image_is(*cut.image(1), lowered), "A has the pixels");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), raised), "B keeps what it had from when it was in front");
}

// The Mac draws a window opening at once and the list that names it comes a moment later. What
// the screen drew in the window below, while the list was the old one, was never that window's.
void a_window_opening_does_not_leave_its_pixels_in_the_window_below() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));

	rfb::Framebuffer screen = screen_of(400, 200, before);
	fill(screen, front_area, under);
	later(std::chrono::milliseconds(100));
	const auto drawn = update(cut, screen, {{front_area.x, front_area.y, front_area.width, front_area.height}});
	check(change_of(drawn, 2) != nullptr, "by the old list the screen is B's, and B takes it");

	later(std::chrono::milliseconds(300));
	const auto changes = arrange(cut, a_over_b(), screen);
	const WindowChange *a = change_of(changes, 1);
	const WindowChange *b = change_of(changes, 2);
	check(a != nullptr && a->fresh, "A begins");
	check(b != nullptr && !b->fresh && points(b->damage) == points(front_area),
		"B is told what it took back, in its pixels");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before), "B has what it had before the Mac drew A");
	check(cut.image(1) != nullptr && whole_image_is(*cut.image(1), under), "A has what the Mac drew");
}

void a_list_two_lags_late_takes_nothing_back() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	rfb::Framebuffer screen = screen_of(400, 200, before);
	fill(screen, front_area, under);
	update(cut, screen, {{front_area.x, front_area.y, front_area.width, front_area.height}});

	later(2 * list_lag);
	const auto changes = arrange(cut, a_over_b(), screen);
	check(change_of(changes, 2) == nullptr, "a list two lags late leaves B as it is");
	check(cut.image(2) != nullptr && pixel(*cut.image(2), 50, 30) == under, "with what the screen drew in it");
}

// A moves 20 points right on the Mac: its old strip shows B, its new one covers B.
void a_window_moving_is_read_from_where_it_went() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	rfb::Framebuffer screen = screen_of(400, 200, before);
	fill(screen, front_area, under);
	arrange(cut, a_over_b(), screen);

	const PixelArea moved_area{80, 20, 80, 60};
	screen = screen_of(400, 200, before);
	fill(screen, front_area, lowered);
	fill(screen, moved_area, under);
	later(std::chrono::milliseconds(100));
	update(cut, screen, {{40, 20, 120, 60}});

	later(std::chrono::milliseconds(300));
	const auto changes = arrange(cut, list_of({window(1, 1, {40, 10, 40, 30}), window(2, 2, behind_box)}), screen);
	check(change_of(changes, 1) != nullptr && !change_of(changes, 1)->fresh, "A only moved");
	if (!image_is_whole(cut, 1) || !image_is_whole(cut, 2)) {
		return;
	}
	check(whole_image_is(*cut.image(1), under), "A is what the Mac drew where it went");
	const WindowImage &b = *cut.image(2);
	check(pixel(b, 50, 30) == lowered && pixel(b, 79, 79) == lowered, "B shows what the Mac drew where A left");
	check(pixel(b, 130, 30) == before && pixel(b, 159, 79) == before, "and has what it had where A went");
	check(pixel(b, 10, 10) == before && pixel(b, 190, 150) == before, "and keeps the rest");
}

void a_resize_starts_a_fresh_image() {
	WindowCut cut;
	rfb::Framebuffer screen = screen_of(400, 200, before);
	fill(screen, front_area, under);
	arrange(cut, a_over_b(), screen);
	update(cut, screen_of(400, 200, redrawn), {{0, 0, 400, 200}});

	// B grows by 10 points
	screen = screen_of(400, 200, raised);
	fill(screen, front_area, under);
	const auto changes = arrange(cut, list_of({window(1, 1, front_box), window(2, 2, {0, 0, 110, 80})}), screen);
	check(changes.size() == 1 && changes[0].window == 2 && changes[0].fresh, "B's image began again");
	check(changes.size() == 1 && changes[0].damage == std::vector<PixelArea>{{0, 0, 220, 160}}, "and is shown whole at its new size");
	check(cut.image(1) != nullptr && whole_image_is(*cut.image(1), redrawn), "A, which did not change size, keeps its image");
	const WindowImage *image = cut.image(2);
	check(image != nullptr && image->area == PixelArea(0, 0, 220, 160), "B has its new size");
	if (image != nullptr && image_is_whole(cut, 2)) {
		check(pixel(*image, 10, 10) == raised, "its visible part is what the screen shows now");
		check(pixel(*image, 50, 30) == 0, "its covered part has had no pixels");
	}

	// the same pixels at another scale: a window of the same size in pixels, drawn at scale 4
	WindowCut other;
	const rfb::Framebuffer big = screen_of(400, 200, before);
	arrange(other, list_of({window(2, 2, {0, 0, 100, 50})}), big);
	check(other.image(2) != nullptr && other.image(2)->area == PixelArea(0, 0, 200, 100) && other.image(2)->scale == 2,
		"the window at scale 2");
	const mac::Display finer{1, {0, 0, 100, 50}, 2, true};
	const auto scaled = arrange(other, list_of({window(2, 2, {0, 0, 50, 25})}, {finer}), big);
	check(scaled.size() == 1 && scaled[0].fresh, "a window drawn at another scale begins again, whatever its size");
	check(other.image(2) != nullptr && other.image(2)->scale == 4 && other.image(2)->area == PixelArea(0, 0, 200, 100),
		"at its new scale");
}

void a_screen_of_another_size_starts_every_image_afresh() {
	WindowCut cut;
	arrange(cut, a_over_b(), screen_of(400, 200, before));
	const auto changes = update(cut, screen_of(401, 200, redrawn), {{0, 0, 401, 200}});
	check(changes.size() == 2 && change_of(changes, 1) != nullptr && change_of(changes, 1)->fresh
			&& change_of(changes, 2) != nullptr && change_of(changes, 2)->fresh,
		"both windows begin again");
	check(cut.image(2) != nullptr && pixel(*cut.image(2), 10, 10) == redrawn, "from the new screen");
}

void a_window_that_only_moves_keeps_its_image() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	rfb::Framebuffer screen = screen_of(400, 200, redrawn);
	const auto changes = arrange(cut, list_of({window(2, 2, {10, 5, 100, 80})}), screen);
	check(changes.empty(), "a move is no new image");
	const WindowImage *image = cut.image(2);
	check(image != nullptr && image->area == PixelArea(20, 10, 200, 160), "it lies at its new place");
	check(image != nullptr && whole_image_is(*image, before), "with the pixels it had");
	fill(screen, {20, 10, 5, 5}, raised);
	const auto drawn = update(cut, screen, {{0, 0, 400, 200}});
	check(change_of(drawn, 2) != nullptr, "the next update comes from the new place");
	check(cut.image(2) != nullptr && pixel(*cut.image(2), 0, 0) == raised && pixel(*cut.image(2), 100, 100) == redrawn,
		"it is copied from there");
}

void a_window_the_list_drops_loses_its_image() {
	WindowCut cut;
	arrange(cut, a_over_b(), screen_of(400, 200, before));
	arrange(cut, list_of({window(1, 1, front_box)}), screen_of(400, 200, before));
	check(cut.image(2) == nullptr && cut.image(1) != nullptr, "B has none, A keeps its");
	const auto back = arrange(cut, a_over_b(), screen_of(400, 200, before));
	check(change_of(back, 2) != nullptr && change_of(back, 2)->fresh, "B begins again when it is back");

	mac::WindowList locked = a_over_b();
	locked.locked = true;
	arrange(cut, locked, screen_of(400, 200, before));
	check(cut.image(1) == nullptr && cut.image(2) == nullptr, "a locked screen has no windows");
}

void the_dock_covers_a_window_though_it_has_no_image() {
	// the Dock is not a window here, but it is on the screen
	WindowCut cut;
	mac::Window dock = window(5, 5, {0, 80, 100, 20}, 20, "Dock");
	dock.bundle = "com.apple.dock";
	arrange(cut, list_of({dock, window(2, 2, {0, 0, 100, 100})}), screen_of(400, 200, before));
	const auto changes = update(cut, screen_of(400, 200, redrawn), {{0, 0, 400, 200}});
	const WindowChange *b = change_of(changes, 2);
	check(cut.image(5) == nullptr, "the Dock has no image");
	check(b != nullptr && points(b->damage) == minus(points(PixelArea{0, 0, 200, 200}), points(PixelArea{0, 160, 200, 40})),
		"but what it covers of a window is not shown of it");
}

// B alone, off the Mac's screen: minimized, its app hidden or on another Space.
mac::WindowList b_away() {
	mac::WindowList list = list_of({window(2, 2, behind_box)});
	list.windows[0].onscreen = false;
	return list;
}

void a_hidden_window_keeps_its_image() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	later(2 * list_lag);
	const auto changes = arrange(cut, b_away(), screen_of(400, 200, redrawn));
	check(changes.empty(), "a window that leaves the screen changes no picture");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before), "it keeps what it last showed");

	const auto drawn = update(cut, screen_of(400, 200, raised), {{0, 0, 400, 200}});
	check(drawn.empty(), "what the screen draws next is not its");
	later(2 * list_lag);
	check(arrange(cut, b_away(), screen_of(400, 200, raised)).empty(), "nor is what a later list says of it");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before), "so it still has its last picture");
}

// The Mac draws a window leaving at once and the list that says so comes a moment later.
void what_the_screen_drew_as_a_window_left_is_taken_back() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	later(std::chrono::milliseconds(100));
	update(cut, screen_of(400, 200, under), {{0, 0, 400, 200}});
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), under), "by the old list the screen is B's");

	later(std::chrono::milliseconds(300));
	const auto changes = arrange(cut, b_away(), screen_of(400, 200, under));
	const WindowChange *b = change_of(changes, 2);
	check(b != nullptr && !b->fresh && points(b->damage) == points(behind_area), "B is told what it took back");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before), "and has the picture it had before it left");
}

void a_window_that_is_back_uses_its_image_again() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	later(2 * list_lag);
	arrange(cut, b_away(), screen_of(400, 200, redrawn));

	later(std::chrono::milliseconds(100));
	const rfb::Framebuffer screen = screen_of(400, 200, raised);
	check(update(cut, screen, {{0, 0, 200, 160}}).empty(), "the Mac draws it back, to no window yet");
	later(std::chrono::milliseconds(300));
	const auto changes = arrange(cut, list_of({window(2, 2, behind_box)}), screen);
	const WindowChange *b = change_of(changes, 2);
	check(b != nullptr && !b->fresh && points(b->damage) == points(behind_area),
		"the window is read as one that came back, whole, not as a new one");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), raised), "with what the screen drew of it");

	// a window that comes back before the screen draws it keeps its last picture until it does
	WindowCut quiet;
	arrange(quiet, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	later(2 * list_lag);
	arrange(quiet, b_away(), screen_of(400, 200, redrawn));
	later(2 * list_lag);
	check(arrange(quiet, list_of({window(2, 2, behind_box)}), screen_of(400, 200, redrawn)).empty(),
		"one back with the screen quiet changes no picture");
	check(quiet.image(2) != nullptr && whole_image_is(*quiet.image(2), before), "it has its last picture");
	const auto next = update(quiet, screen_of(400, 200, raised), {{0, 0, 200, 160}});
	check(change_of(next, 2) != nullptr && whole_image_is(*quiet.image(2), raised), "and the next update shows it");
}

void a_hidden_window_the_list_drops_loses_its_image() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	arrange(cut, b_away(), screen_of(400, 200, before));
	arrange(cut, list_of({window(1, 1, front_box)}), screen_of(400, 200, before));
	check(cut.image(2) == nullptr, "a hidden window the Mac closes has none");

	WindowCut never;
	check(arrange(never, b_away(), screen_of(400, 200, before)).empty(), "a window hidden from the start shows nothing");
	check(never.image(2) == nullptr, "and has no picture to keep");
}

void a_screen_of_another_size_keeps_a_hidden_windows_image() {
	WindowCut cut;
	arrange(cut, list_of({window(2, 2, behind_box)}), screen_of(400, 200, before));
	mac::WindowList list = a_over_b();
	list.windows[1].onscreen = false;
	arrange(cut, list, screen_of(400, 200, before));
	const auto changes = update(cut, screen_of(401, 200, redrawn), {{0, 0, 401, 200}});
	check(change_of(changes, 1) != nullptr && change_of(changes, 1)->fresh, "the window on screen begins again");
	check(cut.image(2) != nullptr && whole_image_is(*cut.image(2), before), "the hidden one keeps its picture");
}

void the_menu_bar_and_a_popup_have_images_of_their_own() {
	WindowCut cut;
	const mac::WindowList list = list_of({
		window(30, 1, {30, 12, 40, 30}, mac::layer::popup_menu),
		window(21, 7, {150, 0, 20, 12}, mac::layer::status_item, "SystemUIServer"),
		window(20, 8, {0, 0, 200, 12}, mac::layer::menu_bar, "Window Server"),
		window(1, 1, {0, 0, 100, 80}),
	});
	const mac::Classification classes = mac::classify(list);
	check(classes.menu_bar.has_value() && classes.popups.size() == 1, "the fixture has a menu bar and a popup");
	const auto changes = cut.arrange(list, classes, screen_of(400, 200, before), now);
	check(changes.size() == 3, "an image for the window, the strip and the popup");
	check(cut.image(20) != nullptr && cut.image(20)->area == PixelArea(0, 0, 400, 24), "the menu bar is one image of its strip");
	check(cut.image(30) != nullptr && cut.image(30)->area == PixelArea(60, 24, 80, 60), "a popup is cut like a window");
	check(cut.image(21) == nullptr, "a status item has none of its own");

	const auto drawn = update(cut, screen_of(400, 200, redrawn), {{0, 0, 400, 200}});
	const WindowChange *bar = change_of(drawn, 20);
	const WindowChange *menu = change_of(drawn, 30);
	const WindowChange *app = change_of(drawn, 1);
	check(bar != nullptr && points(bar->damage) == points(PixelArea{0, 0, 400, 24}), "the bar's pieces do not hide each other");
	check(menu != nullptr && points(menu->damage) == points(PixelArea{0, 0, 80, 60}), "the menu is whole, in front of all");
	const Points strip = points(PixelArea{0, 0, 400, 24});
	const Points popup = points(PixelArea{60, 24, 80, 60});
	check(app != nullptr && points(app->damage) == minus(minus(points(PixelArea{0, 0, 200, 160}), strip), popup),
		"the window shows less the bar and the menu in front of it");
}

} // namespace

int main() {
	a_window_is_cut_at_its_bounds_times_the_scale();
	a_display_origin_is_the_screens_top_left();
	a_scale_one_display_is_cut_at_scale_one();
	the_scale_is_the_pictures_size_over_the_displays();
	the_picture_may_be_a_pixel_off();
	a_picture_that_holds_two_displays_is_no_scale_of_the_main_one();
	a_picture_no_scale_of_the_display_is_refused();
	a_screen_in_points_is_cut_in_points();
	a_screen_that_holds_two_displays_cuts_nothing();
	a_window_off_the_main_display_is_left_out();
	a_window_straddling_the_main_display_is_cut_to_the_part_on_it();
	a_list_without_a_main_display_cuts_nothing();
	a_covered_part_keeps_its_last_pixels();
	damage_is_clipped_to_what_shows();
	a_window_raised_and_lowered();
	a_window_opening_does_not_leave_its_pixels_in_the_window_below();
	a_list_two_lags_late_takes_nothing_back();
	a_window_moving_is_read_from_where_it_went();
	a_resize_starts_a_fresh_image();
	a_screen_of_another_size_starts_every_image_afresh();
	a_window_that_only_moves_keeps_its_image();
	a_window_the_list_drops_loses_its_image();
	the_dock_covers_a_window_though_it_has_no_image();
	the_menu_bar_and_a_popup_have_images_of_their_own();
	a_hidden_window_keeps_its_image();
	what_the_screen_drew_as_a_window_left_is_taken_back();
	a_window_that_is_back_uses_its_image_again();
	a_hidden_window_the_list_drops_loses_its_image();
	a_screen_of_another_size_keeps_a_hidden_windows_image();
	return unit::summary();
}
