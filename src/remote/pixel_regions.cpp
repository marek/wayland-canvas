#include "remote/pixel_regions.h"

#include <algorithm>

namespace remote {

PixelArea overlap(const PixelArea &a, const PixelArea &b) {
	if (a.empty() || b.empty()) {
		return {};
	}
	const int left = std::max(a.x, b.x);
	const int top = std::max(a.y, b.y);
	const int right = std::min(a.x + a.width, b.x + b.width);
	const int bottom = std::min(a.y + a.height, b.y + b.height);
	if (right <= left || bottom <= top) {
		return {};
	}
	return {left, top, right - left, bottom - top};
}

std::vector<PixelArea> moved(std::span<const PixelArea> areas, int dx, int dy) {
	std::vector<PixelArea> shifted;
	shifted.reserve(areas.size());
	for (const PixelArea &area : areas) {
		shifted.push_back(moved(area, dx, dy));
	}
	return shifted;
}

namespace {

// `piece` less `hole`, appended to `rest`: the strips above and below the hole across the whole
// piece, and those beside the hole between them.
void cut_hole(const PixelArea &piece, const PixelArea &hole, std::vector<PixelArea> &rest) {
	const PixelArea shared = overlap(piece, hole);
	if (shared.empty()) {
		rest.push_back(piece);
		return;
	}
	const int right = piece.x + piece.width;
	const int bottom = piece.y + piece.height;
	const int shared_right = shared.x + shared.width;
	const int shared_bottom = shared.y + shared.height;
	if (shared.y > piece.y) {
		rest.push_back({piece.x, piece.y, piece.width, shared.y - piece.y});
	}
	if (shared.x > piece.x) {
		rest.push_back({piece.x, shared.y, shared.x - piece.x, shared.height});
	}
	if (shared_right < right) {
		rest.push_back({shared_right, shared.y, right - shared_right, shared.height});
	}
	if (shared_bottom < bottom) {
		rest.push_back({piece.x, shared_bottom, piece.width, bottom - shared_bottom});
	}
}

} // namespace

std::vector<PixelArea> united(std::span<const PixelArea> areas) {
	std::vector<PixelArea> covered;
	for (const PixelArea &area : areas) {
		const std::vector<PixelArea> fresh = without(area, covered);
		covered.insert(covered.end(), fresh.begin(), fresh.end());
	}
	return covered;
}

std::vector<PixelArea> without(const PixelArea &area, std::span<const PixelArea> holes) {
	std::vector<PixelArea> pieces;
	if (!area.empty()) {
		pieces.push_back(area);
	}
	std::vector<PixelArea> rest;
	for (const PixelArea &hole : holes) {
		if (hole.empty()) {
			continue;
		}
		rest.clear();
		for (const PixelArea &piece : pieces) {
			cut_hole(piece, hole, rest);
		}
		pieces.swap(rest);
	}
	return pieces;
}

std::vector<PixelArea> without(std::span<const PixelArea> areas, std::span<const PixelArea> holes) {
	std::vector<PixelArea> rest;
	for (const PixelArea &area : united(areas)) {
		const std::vector<PixelArea> pieces = without(area, holes);
		rest.insert(rest.end(), pieces.begin(), pieces.end());
	}
	return rest;
}

std::vector<PixelArea> within(std::span<const PixelArea> areas, std::span<const PixelArea> regions) {
	const std::vector<PixelArea> region_pieces = united(regions);
	std::vector<PixelArea> shared;
	for (const PixelArea &area : united(areas)) {
		for (const PixelArea &region : region_pieces) {
			if (const PixelArea both = overlap(area, region); !both.empty()) {
				shared.push_back(both);
			}
		}
	}
	return shared;
}

} // namespace remote
