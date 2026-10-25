#include "windows/switcher_layout.h"

#include <algorithm>
#include "core/config.h"

SwitcherLayout switcher_layout(std::size_t count, int width, int height,
		std::size_t first_row) {
	using config::switcher_gap;
	using config::switcher_pad;
	using config::switcher_tile_h;
	using config::switcher_tile_w;

	int room_w = std::max(width - 2 * config::switcher_margin - 2 * switcher_pad,
		switcher_tile_w);
	int room_h = std::max(height - 2 * config::switcher_margin - 2 * switcher_pad,
		switcher_tile_h);
	int fit_columns = (room_w + switcher_gap) / (switcher_tile_w + switcher_gap);
	int fit_rows = (room_h + switcher_gap) / (switcher_tile_h + switcher_gap);

	SwitcherLayout layout;
	layout.columns = static_cast<int>(std::clamp<std::size_t>(count, 1,
		static_cast<std::size_t>(std::max(fit_columns, 1))));
	std::size_t columns = static_cast<std::size_t>(layout.columns);
	layout.total_rows = (count + columns - 1) / columns;
	layout.visible_rows = std::min(layout.total_rows,
		static_cast<std::size_t>(std::max(fit_rows, 1)));
	layout.first_row = std::min(first_row, layout.total_rows - layout.visible_rows);

	int rows = static_cast<int>(std::max<std::size_t>(layout.visible_rows, 1));
	int panel_w = layout.columns * switcher_tile_w + (layout.columns - 1) * switcher_gap
		+ 2 * switcher_pad;
	int panel_h = rows * switcher_tile_h + (rows - 1) * switcher_gap + 2 * switcher_pad;
	layout.panel = {(width - panel_w) / 2, (height - panel_h) / 2, panel_w, panel_h};

	for (std::size_t row = 0; row < layout.visible_rows; row++) {
		std::size_t first = (layout.first_row + row) * columns;
		std::size_t in_row = std::min(columns, count - first);
		int offset = static_cast<int>(columns - in_row)
			* (switcher_tile_w + switcher_gap) / 2;
		for (std::size_t col = 0; col < in_row; col++) {
			SwitcherTile tile;
			tile.index = first + col;
			tile.box = {
				layout.panel.x + switcher_pad + offset
					+ static_cast<int>(col) * (switcher_tile_w + switcher_gap),
				layout.panel.y + switcher_pad
					+ static_cast<int>(row) * (switcher_tile_h + switcher_gap),
				switcher_tile_w, switcher_tile_h};
			tile.header = {tile.box.x, tile.box.y, switcher_tile_w, config::switcher_header_h};
			tile.thumb = {tile.box.x + 8, tile.box.y + config::switcher_header_h,
				switcher_tile_w - 16, switcher_tile_h - config::switcher_header_h - 8};
			layout.tiles.push_back(tile);
		}
	}
	return layout;
}

std::optional<std::size_t> SwitcherLayout::tile_at(double x, double y) const {
	for (const SwitcherTile &tile : tiles) {
		if (wlr_box_contains_point(&tile.box, x, y)) {
			return tile.index;
		}
	}
	return std::nullopt;
}

std::size_t switcher_first_row(const SwitcherLayout &layout, std::size_t selected) {
	if (layout.columns <= 0 || layout.visible_rows == 0) {
		return 0;
	}
	std::size_t row = selected / static_cast<std::size_t>(layout.columns);
	if (row < layout.first_row) {
		return row;
	}
	if (row >= layout.first_row + layout.visible_rows) {
		return row + 1 - layout.visible_rows;
	}
	return layout.first_row;
}

std::optional<std::size_t> switcher_start(std::size_t count, bool front_focused,
		bool backward) {
	if (count == 0 || (count == 1 && front_focused)) {
		return std::nullopt;
	}
	if (backward) {
		return count - 1;
	}
	return front_focused ? 1 : 0;
}

std::size_t switcher_step(std::size_t count, int columns, std::size_t selected,
		int dx, int dy) {
	if (count == 0) {
		return 0;
	}
	long cols = std::max(columns, 1);
	long last = static_cast<long>(count) - 1;
	long at = static_cast<long>(std::min(selected, count - 1));
	if (dx != 0) {
		long n = static_cast<long>(count);
		return static_cast<std::size_t>(((at + dx) % n + n) % n);
	}
	if (dy < 0) {
		return static_cast<std::size_t>(at >= cols ? at - cols : at);
	}
	if (dy > 0) {
		if (at + cols <= last) {
			return static_cast<std::size_t>(at + cols);
		}
		// The row below is short and has no entry under this one: its last.
		bool below = at / cols < last / cols;
		return static_cast<std::size_t>(below ? last : at);
	}
	return static_cast<std::size_t>(at);
}
