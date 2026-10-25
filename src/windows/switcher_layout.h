#pragma once

#include <cstddef>
#include <optional>
#include <vector>
#include "core/wlr.h"

// The window switcher's boxes on an output, output-local logical px, shared by
// drawing, hit-testing and the tests that click it, and the selection's moves.

// One entry's tile.
struct SwitcherTile {
	std::size_t index = 0; // into the entries
	wlr_box box{};
	wlr_box header{}; // the icon and the title
	wlr_box thumb{}; // the window's picture
};

struct SwitcherLayout {
	wlr_box panel{};
	int columns = 1;
	std::size_t total_rows = 0;
	std::size_t visible_rows = 0;
	std::size_t first_row = 0;
	// The tiles in view, row by row; a short last row is centred.
	std::vector<SwitcherTile> tiles;

	// The entry whose tile holds the point.
	std::optional<std::size_t> tile_at(double x, double y) const;
};

// The panel for `count` entries on an output of `width` x `height` logical px:
// centred, as many columns as fit and as many rows as fit, from `first_row`
// (clamped so the last row is in view when the rows are fewer than all).
SwitcherLayout switcher_layout(std::size_t count, int width, int height,
	std::size_t first_row);

// The first row that keeps `selected` in view, moving `layout.first_row` as
// little as it can.
std::size_t switcher_first_row(const SwitcherLayout &layout, std::size_t selected);

// The entry the selection starts on when the switcher opens: the one used
// before the front one when the front one holds the focus, else the front one;
// going backwards, the least recently used. nullopt when there is nothing to
// go to.
std::optional<std::size_t> switcher_start(std::size_t count, bool front_focused,
	bool backward);

// The selection after a step of (dx, dy), a column or a row at a time:
// sideways wraps round all the entries, a row up or down stops at the edge
// (a short last row is reached by its last entry).
std::size_t switcher_step(std::size_t count, int columns, std::size_t selected,
	int dx, int dy);
