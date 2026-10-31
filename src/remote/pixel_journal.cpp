#include "remote/pixel_journal.h"

#include <algorithm>

#include "remote/pixel_regions.h"

namespace remote {

namespace {

int tiles_across(int size, int tile_size) {
	return (size + tile_size - 1) / tile_size;
}

// Calls `visit(tile index, the tile's area)` for each tile of a `width` x `height` picture that
// `area`, already inside the picture, touches.
template <typename Visit>
void each_tile(const PixelArea &area, int width, int height, int tile_size, Visit visit) {
	const int columns = tiles_across(width, tile_size);
	for (int row = area.y / tile_size; row <= (area.y + area.height - 1) / tile_size; row++) {
		for (int column = area.x / tile_size; column <= (area.x + area.width - 1) / tile_size; column++) {
			const int x = column * tile_size;
			const int y = row * tile_size;
			visit(static_cast<std::size_t>(row * columns + column),
				PixelArea{x, y, std::min(tile_size, width - x), std::min(tile_size, height - y)});
		}
	}
}

bool fits(std::size_t size, int width, int height) {
	return width > 0 && height > 0 && size >= static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

} // namespace

PixelJournal::Span &PixelJournal::current(Instant now, int tile_count) {
	if (!newer_.tiles.empty() && now - newer_.begin >= list_lag) {
		older_ = std::move(newer_);
		newer_ = {};
	}
	if (newer_.tiles.empty()) {
		newer_.begin = now;
		newer_.tiles.resize(static_cast<std::size_t>(tile_count));
	}
	return newer_;
}

void PixelJournal::keep(std::span<const std::uint32_t> pixels, int width, int height,
		std::span<const PixelArea> pieces, Instant now) {
	if (pieces.empty() || !fits(pixels.size(), width, height)) {
		return;
	}
	Span &span = current(now, tiles_across(width, tile_size) * tiles_across(height, tile_size));
	const auto columns = static_cast<std::size_t>(width);
	for (const PixelArea &piece : pieces) {
		const PixelArea inside = overlap(piece, {0, 0, width, height});
		if (inside.empty()) {
			continue;
		}
		each_tile(inside, width, height, tile_size, [&](std::size_t tile, const PixelArea &area) {
			std::vector<std::uint32_t> &saved = span.tiles[tile];
			if (!saved.empty()) {
				return;
			}
			saved.reserve(static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height));
			for (int row = area.y; row < area.y + area.height; row++) {
				const auto from = pixels.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(row) * columns
					+ static_cast<std::size_t>(area.x));
				saved.insert(saved.end(), from, from + area.width);
			}
		});
	}
}

const std::vector<std::uint32_t> *PixelJournal::saved(std::size_t tile, Instant now) const {
	for (const Span *span : {&older_, &newer_}) {
		// a span's writes all fall in the `list_lag` after its begin: none of the last lag's are in one that began before twice that
		if (tile < span->tiles.size() && !span->tiles[tile].empty() && now - span->begin < 2 * list_lag) {
			return &span->tiles[tile];
		}
	}
	return nullptr;
}

std::vector<PixelArea> PixelJournal::restore(std::span<std::uint32_t> pixels, int width, int height,
		std::span<const PixelArea> pieces, Instant now) const {
	std::vector<PixelArea> put_back;
	if (!fits(pixels.size(), width, height)) {
		return put_back;
	}
	const auto columns = static_cast<std::size_t>(width);
	for (const PixelArea &piece : pieces) {
		const PixelArea inside = overlap(piece, {0, 0, width, height});
		if (inside.empty()) {
			continue;
		}
		each_tile(inside, width, height, tile_size, [&](std::size_t tile, const PixelArea &area) {
			const std::vector<std::uint32_t> *kept = saved(tile, now);
			const PixelArea part = overlap(area, inside);
			if (kept == nullptr || part.empty()) {
				return;
			}
			for (int row = part.y; row < part.y + part.height; row++) {
				const auto from = kept->begin() + static_cast<std::ptrdiff_t>(
					static_cast<std::size_t>(row - area.y) * static_cast<std::size_t>(area.width)
					+ static_cast<std::size_t>(part.x - area.x));
				std::copy_n(from, part.width, pixels.begin() + static_cast<std::ptrdiff_t>(
					static_cast<std::size_t>(row) * columns + static_cast<std::size_t>(part.x)));
			}
			put_back.push_back(part);
		});
	}
	return put_back;
}

} // namespace remote
