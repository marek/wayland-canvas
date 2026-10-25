// Unit tests for src/windows/switcher_layout.cpp: the window switcher's panel,
// its tiles' hit-test and how the selection starts and moves. Self-contained:
// no framework. Run via `meson test` (test 'switcher-layout').

#include <set>
#include "check.h"
#include "core/config.h"
#include "windows/switcher_layout.h"

namespace {

using unit::check;

bool inside(const wlr_box &inner, const wlr_box &outer) {
	return inner.x >= outer.x && inner.y >= outer.y
		&& inner.x + inner.width <= outer.x + outer.width
		&& inner.y + inner.height <= outer.y + outer.height;
}

bool apart(const wlr_box &a, const wlr_box &b) {
	return a.x + a.width <= b.x || b.x + b.width <= a.x
		|| a.y + a.height <= b.y || b.y + b.height <= a.y;
}

void test_few_entries() {
	SwitcherLayout layout = switcher_layout(3, 1920, 1080, 0);
	check(layout.columns == 3 && layout.total_rows == 1 && layout.visible_rows == 1,
		"three entries are one row of three");
	check(layout.tiles.size() == 3, "a tile each");
	// Centred on the output.
	check(layout.panel.x * 2 + layout.panel.width == 1920, "centred sideways");
	check(layout.panel.y * 2 + layout.panel.height == 1080, "centred vertically");
	for (std::size_t i = 0; i < layout.tiles.size(); i++) {
		const SwitcherTile &tile = layout.tiles[i];
		check(tile.index == i, "the tiles run in order");
		check(inside(tile.box, layout.panel), "a tile lies in the panel");
		check(inside(tile.header, tile.box) && inside(tile.thumb, tile.box),
			"the header and the picture lie in the tile");
		check(apart(tile.header, tile.thumb), "the header and the picture do not overlap");
		for (std::size_t j = i + 1; j < layout.tiles.size(); j++) {
			check(apart(tile.box, layout.tiles[j].box), "tiles do not overlap");
		}
	}
}

void test_hit() {
	SwitcherLayout layout = switcher_layout(5, 1920, 1080, 0);
	for (const SwitcherTile &tile : layout.tiles) {
		check(layout.tile_at(tile.box.x + tile.box.width / 2.0,
			tile.box.y + tile.box.height / 2.0) == tile.index, "a tile's centre is its own");
	}
	check(!layout.tile_at(0, 0).has_value(), "outside the panel hits nothing");
	check(!layout.tile_at(layout.panel.x + 1, layout.panel.y + 1).has_value(),
		"the panel's padding hits nothing");
}

void test_wraps_into_rows() {
	// 1200 px: room for a few columns only.
	SwitcherLayout layout = switcher_layout(9, 1200, 1080, 0);
	check(layout.columns > 1 && layout.columns < 9, "nine entries need more than one row");
	check(layout.total_rows == (9u + layout.columns - 1) / layout.columns, "the rows");
	check(layout.tiles.size() == 9, "every entry has a tile when the rows fit");
	check(inside(layout.panel, {0, 0, 1200, 1080}), "the panel lies on the output");
	// The short last row is centred under the full ones.
	const SwitcherTile &last = layout.tiles.back();
	const SwitcherTile &first = layout.tiles.front();
	if (9 % layout.columns != 0) {
		check(last.box.x > first.box.x, "a short last row is centred");
	}
	std::set<std::size_t> seen;
	for (const SwitcherTile &tile : layout.tiles) {
		seen.insert(tile.index);
	}
	check(seen.size() == 9, "every entry once");
}

void test_scrolling_rows() {
	// A short output: only some rows fit, the rest scroll.
	SwitcherLayout all = switcher_layout(40, 1000, 500, 0);
	check(all.visible_rows < all.total_rows, "not every row fits");
	check(all.panel.y >= 0 && all.panel.y + all.panel.height <= 500, "the panel fits");
	check(all.tiles.size() == all.visible_rows * static_cast<std::size_t>(all.columns),
		"the visible rows are full");

	SwitcherLayout late = switcher_layout(40, 1000, 500, 1000);
	check(late.first_row == late.total_rows - late.visible_rows,
		"the first row is clamped so the last row is in view");
	check(late.tiles.back().index == 39, "the last entry is in view");

	// The row of the selection stays in view, moving the window least.
	check(switcher_first_row(all, 0) == 0, "the first entry shows at the top");
	std::size_t beyond = static_cast<std::size_t>(all.columns) * all.visible_rows;
	check(switcher_first_row(all, beyond) == 1, "one row down brings the next row in");
	check(switcher_first_row(late, 0) == 0, "back up to the first row");
	std::size_t inside_row = (late.first_row + 1) * static_cast<std::size_t>(late.columns);
	check(switcher_first_row(late, inside_row) == late.first_row,
		"a row in view leaves it alone");
}

void test_tiny_output() {
	SwitcherLayout layout = switcher_layout(4, 100, 80, 0);
	check(layout.columns == 1 && layout.visible_rows == 1, "one tile fits at least");
	check(layout.tiles.size() == 1, "one tile");
	SwitcherLayout none = switcher_layout(0, 1920, 1080, 0);
	check(none.tiles.empty(), "no entries, no tiles");
}

void test_start() {
	check(!switcher_start(0, false, false).has_value(), "nothing to go to without windows");
	check(!switcher_start(1, true, false).has_value(), "a lone focused window is a no-op");
	check(!switcher_start(1, true, true).has_value(), "also going backwards");
	check(switcher_start(1, false, false) == 0u, "a lone window without the focus is gone to");
	check(switcher_start(3, true, false) == 1u, "the previous window, the focused one first");
	check(switcher_start(3, false, false) == 0u, "the most recent when none has the focus");
	check(switcher_start(3, true, true) == 2u, "backwards: the least recent");
	check(switcher_start(2, true, true) == 1u, "two windows: the other either way");
}

void test_step() {
	// Sideways wraps round every entry.
	check(switcher_step(5, 3, 0, 1, 0) == 1u, "right");
	check(switcher_step(5, 3, 4, 1, 0) == 0u, "right from the last wraps");
	check(switcher_step(5, 3, 0, -1, 0) == 4u, "left from the first wraps");
	// Up and down move a row and stop at the edge.
	check(switcher_step(5, 3, 0, 0, 1) == 3u, "down");
	check(switcher_step(5, 3, 3, 0, -1) == 0u, "up");
	check(switcher_step(5, 3, 1, 0, -1) == 1u, "up from the first row stays");
	check(switcher_step(5, 3, 3, 0, 1) == 3u, "down from the last row stays");
	check(switcher_step(5, 3, 2, 0, 1) == 4u, "down onto a short row lands on its last entry");
	check(switcher_step(1, 1, 0, 1, 0) == 0u, "one entry: the same");
	check(switcher_step(0, 1, 0, 1, 0) == 0u, "no entries: nothing moves");
}

} // namespace

int main() {
	test_few_entries();
	test_hit();
	test_wraps_into_rows();
	test_scrolling_rows();
	test_tiny_output();
	test_start();
	test_step();
	return unit::summary();
}
