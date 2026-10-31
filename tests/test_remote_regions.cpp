// Unit tests for src/remote/pixel_regions.cpp: the arithmetic on rectangles of whole pixels that
// cutting a window out of the remote screen needs. Run via `meson test` (test 'remote-regions').

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "check.h"
#include "remote/pixel_regions.h"

namespace {

using unit::check;
using namespace remote;

using Areas = std::vector<PixelArea>;

// The pixels the tests draw in: from -origin up to size - origin on both axes.
constexpr int origin = 4;
constexpr int size = 20;

// How many of `areas` cover each pixel of the grid; a pixel outside it is a failure of its own.
struct Cover {
	std::array<int, size * size> count{};
	bool outside = false;

	explicit Cover(const Areas &areas) {
		for (const PixelArea &area : areas) {
			for (int y = area.y; y < area.y + area.height; y++) {
				for (int x = area.x; x < area.x + area.width; x++) {
					const int column = x + origin;
					const int row = y + origin;
					if (column < 0 || column >= size || row < 0 || row >= size) {
						outside = true;
						continue;
					}
					count[static_cast<std::size_t>(row * size + column)]++;
				}
			}
		}
	}

	bool disjoint() const {
		for (const int each : count) {
			if (each > 1) {
				return false;
			}
		}
		return true;
	}

	int pixels() const {
		int total = 0;
		for (const int each : count) {
			total += each > 0 ? 1 : 0;
		}
		return total;
	}

	bool covers(int x, int y) const {
		return count[static_cast<std::size_t>((y + origin) * size + x + origin)] > 0;
	}
};

std::string show(const Areas &areas) {
	std::string text;
	for (const PixelArea &area : areas) {
		text += std::format("({}, {}, {}x{}) ", area.x, area.y, area.width, area.height);
	}
	return text;
}

// `got` holds exactly the pixels for which `wanted(x, y)` is true, each once.
template <typename F>
void expect_exact(const Areas &got, F wanted, const std::string &what) {
	const Cover cover(got);
	check(!cover.outside, what + ": nothing lies outside the grid: " + show(got));
	check(cover.disjoint(), what + ": no pixel is covered twice: " + show(got));
	int mismatches = 0;
	for (int y = -origin; y < size - origin; y++) {
		for (int x = -origin; x < size - origin; x++) {
			mismatches += cover.covers(x, y) != wanted(x, y) ? 1 : 0;
		}
	}
	check(mismatches == 0, std::format("{}: {} pixels differ in {}", what, mismatches, show(got)));
}

bool in(const PixelArea &area, int x, int y) {
	return x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height;
}

bool in_any(const Areas &areas, int x, int y) {
	for (const PixelArea &area : areas) {
		if (in(area, x, y)) {
			return true;
		}
	}
	return false;
}

void overlap_is_the_shared_part() {
	check(overlap({0, 0, 10, 10}, {5, 5, 10, 10}) == PixelArea(5, 5, 5, 5), "a corner of each");
	check(overlap({0, 0, 10, 10}, {2, 3, 4, 5}) == PixelArea(2, 3, 4, 5), "one inside the other");
	check(overlap({2, 3, 4, 5}, {0, 0, 10, 10}) == PixelArea(2, 3, 4, 5), "in either order");
	check(overlap({-5, -5, 10, 10}, {-2, -2, 10, 10}) == PixelArea(-2, -2, 7, 7), "in negative places");
	check(overlap({0, 0, 10, 10}, {0, 0, 10, 10}) == PixelArea(0, 0, 10, 10), "the same area");
}

void areas_that_only_touch_share_nothing() {
	check(overlap({0, 0, 10, 10}, {10, 0, 10, 10}).empty(), "side by side");
	check(overlap({0, 0, 10, 10}, {0, 10, 10, 10}).empty(), "one above the other");
	check(overlap({0, 0, 10, 10}, {10, 10, 5, 5}).empty(), "meeting at a corner");
	check(overlap({0, 0, 10, 10}, {20, 20, 5, 5}).empty(), "far apart");
	check(overlap({0, 0, 10, 10}, {9, 9, 5, 5}) == PixelArea(9, 9, 1, 1), "one pixel in is one pixel shared");
}

void an_empty_area_shares_nothing() {
	check(overlap({0, 0, 0, 10}, {0, 0, 10, 10}).empty(), "no width");
	check(overlap({0, 0, 10, 10}, {3, 3, 5, 0}).empty(), "no height");
	check(overlap({0, 0, -3, 10}, {-5, 0, 10, 10}).empty(), "a negative width is empty, not a reach to the left");
}

void a_rectangle_less_nothing_is_itself() {
	const PixelArea area{2, 3, 6, 5};
	expect_exact(without(area, {}), [&](int x, int y) { return in(area, x, y); }, "less no holes");
	const Areas far{{10, 10, 3, 3}, {-3, -3, 2, 2}, {8, 3, 2, 5}};
	expect_exact(without(area, far), [&](int x, int y) { return in(area, x, y); }, "less holes that miss it");
	const Areas empty{{4, 4, 0, 3}, {4, 4, 3, 0}};
	expect_exact(without(area, empty), [&](int x, int y) { return in(area, x, y); }, "less empty holes");
	check(without(PixelArea{3, 3, 0, 4}, far).empty(), "an empty area has nothing to keep");
}

void a_hole_in_the_middle_leaves_a_frame() {
	const PixelArea area{0, 0, 10, 8};
	const PixelArea hole{3, 2, 4, 3};
	const Areas pieces = without(area, Areas{hole});
	expect_exact(pieces, [&](int x, int y) { return in(area, x, y) && !in(hole, x, y); }, "a hole inside");
	check(Cover(pieces).pixels() == 10 * 8 - 4 * 3, "the frame is the area less the hole");
}

void a_hole_that_covers_it_leaves_nothing() {
	const PixelArea area{2, 2, 5, 5};
	check(without(area, Areas{{2, 2, 5, 5}}).empty(), "the same size");
	check(without(area, Areas{{0, 0, 20, 20}}).empty(), "a larger one");
	check(without(area, Areas{{1, 1, 4, 7}, {4, 1, 4, 7}}).empty(), "two that together cover it");
}

void holes_cut_at_the_pixel() {
	const PixelArea area{0, 0, 6, 6};
	const std::array<PixelArea, 8> single_pixels = {{
		{0, 0, 1, 1}, {5, 0, 1, 1}, {0, 5, 1, 1}, {5, 5, 1, 1},
		{3, 0, 1, 1}, {0, 3, 1, 1}, {5, 3, 1, 1}, {3, 5, 1, 1},
	}};
	for (const PixelArea &hole : single_pixels) {
		expect_exact(without(area, Areas{hole}), [&](int x, int y) { return in(area, x, y) && !in(hole, x, y); },
			std::format("a pixel hole at ({}, {})", hole.x, hole.y));
	}
	// a hole that reaches past the edge removes only what it covers
	const PixelArea reach{4, -3, 10, 5};
	expect_exact(without(area, Areas{reach}), [&](int x, int y) { return in(area, x, y) && !in(reach, x, y); },
		"a hole over the corner");
}

void overlapping_holes_are_taken_out_once() {
	const PixelArea area{0, 0, 12, 12};
	const Areas holes{{2, 2, 6, 6}, {5, 5, 6, 6}, {2, 2, 6, 6}};
	expect_exact(without(area, holes), [&](int x, int y) { return in(area, x, y) && !in_any(holes, x, y); },
		"holes over each other");
}

void a_union_counts_each_pixel_once() {
	const Areas areas{{0, 0, 6, 6}, {3, 3, 6, 6}, {0, 0, 6, 6}, {20, 20, 0, 5}, {10, 0, 2, 2}};
	expect_exact(united(areas), [&](int x, int y) { return in_any(areas, x, y); }, "overlapping areas");
	check(united(Areas{}).empty(), "the union of nothing");
	check(united(Areas{{1, 1, 0, 0}}).empty(), "the union of an empty area");
	const Areas touching{{0, 0, 3, 3}, {3, 0, 3, 3}};
	expect_exact(united(touching), [&](int x, int y) { return in_any(touching, x, y); }, "areas that touch");
}

void a_set_less_a_set() {
	const Areas areas{{0, 0, 8, 8}, {4, 4, 8, 8}};
	const Areas holes{{2, 2, 4, 4}, {9, 9, 5, 5}, {6, 0, 1, 12}};
	expect_exact(without(areas, holes),
		[&](int x, int y) { return in_any(areas, x, y) && !in_any(holes, x, y); }, "overlapping areas less holes");
	expect_exact(without(areas, Areas{}),
		[&](int x, int y) { return in_any(areas, x, y); }, "less nothing, the overlap is still counted once");
	check(without(areas, Areas{{0, 0, 20, 20}}).empty(), "less what covers all");
}

void the_intersection_of_two_sets() {
	const Areas areas{{0, 0, 8, 8}, {6, 6, 6, 6}};
	const Areas regions{{4, 0, 4, 10}, {7, 7, 2, 2}, {7, 7, 2, 2}};
	expect_exact(within(areas, regions),
		[&](int x, int y) { return in_any(areas, x, y) && in_any(regions, x, y); }, "two sets");
	check(within(areas, Areas{}).empty(), "with nothing");
	check(within(Areas{}, regions).empty(), "of nothing");
	check(within(Areas{{0, 0, 3, 3}}, Areas{{3, 0, 3, 3}}).empty(), "sets that only touch share nothing");
}

void moving_shifts_every_area() {
	check(moved(PixelArea{3, 4, 5, 6}, -3, 2) == PixelArea(0, 6, 5, 6), "one area");
	const Areas shifted = moved(Areas{{0, 0, 1, 1}, {2, 3, 4, 5}}, 10, -1);
	check(shifted == Areas({{10, -1, 1, 1}, {12, 2, 4, 5}}), "a list: " + show(shifted));
	check(moved(Areas{}, 5, 5).empty(), "nothing");
}

// A small deterministic generator, so a failure repeats.
struct Random {
	std::uint32_t state = 12345;

	int below(int limit) {
		state = state * 1664525u + 1013904223u;
		return static_cast<int>((state >> 8) % static_cast<std::uint32_t>(limit));
	}

	PixelArea area() {
		return {below(12) - 2, below(12) - 2, below(7), below(7)};
	}

	Areas set() {
		Areas areas;
		const int count = below(5);
		for (int i = 0; i < count; i++) {
			areas.push_back(area());
		}
		return areas;
	}
};

// Whatever the sets, each operation holds exactly the pixels it names.
void every_operation_is_exact_on_random_sets() {
	Random random;
	for (int round = 0; round < 400; round++) {
		const Areas a = random.set();
		const Areas b = random.set();
		const PixelArea one = random.area();
		const std::string what = std::format("round {}: {} | {}", round, show(a), show(b));
		expect_exact(united(a), [&](int x, int y) { return in_any(a, x, y); }, what + " united");
		expect_exact(without(one, b), [&](int x, int y) { return in(one, x, y) && !in_any(b, x, y); },
			what + " one less");
		expect_exact(without(a, b),
			[&](int x, int y) { return in_any(a, x, y) && !in_any(b, x, y); }, what + " less");
		expect_exact(within(a, b), [&](int x, int y) { return in_any(a, x, y) && in_any(b, x, y); },
			what + " within");
		const PixelArea shared = overlap(one, a.empty() ? PixelArea() : a.front());
		const PixelArea reverse = overlap(a.empty() ? PixelArea() : a.front(), one);
		check(shared == reverse, what + ": overlap is the same either way round");
	}
}

} // namespace

int main() {
	overlap_is_the_shared_part();
	areas_that_only_touch_share_nothing();
	an_empty_area_shares_nothing();
	a_rectangle_less_nothing_is_itself();
	a_hole_in_the_middle_leaves_a_frame();
	a_hole_that_covers_it_leaves_nothing();
	holes_cut_at_the_pixel();
	overlapping_holes_are_taken_out_once();
	a_union_counts_each_pixel_once();
	a_set_less_a_set();
	the_intersection_of_two_sets();
	moving_shifts_every_area();
	every_operation_is_exact_on_random_sets();
	return unit::summary();
}
