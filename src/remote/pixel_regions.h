#pragma once

#include <span>
#include <vector>

#include "remote/pointer_mapper.h"

// The arithmetic on areas of the remote screen that cutting a window out of it needs
// (docs/intents/apps/remote-desktops.md, Windows one by one): what a set of areas less another
// covers, the union, the intersection, exact on pixel edges. A set is a list of areas that may
// overlap and may be empty ones; what a function returns is a list of areas that do not overlap,
// holding exactly the pixels of the set. Nothing here links wlroots.
namespace remote {

// The part both areas cover; empty when they share none.
PixelArea overlap(const PixelArea &a, const PixelArea &b);

constexpr PixelArea moved(const PixelArea &area, int dx, int dy) {
	return {area.x + dx, area.y + dy, area.width, area.height};
}

std::vector<PixelArea> moved(std::span<const PixelArea> areas, int dx, int dy);

// Every pixel `areas` cover, once.
std::vector<PixelArea> united(std::span<const PixelArea> areas);

// `area` less what `holes` cover.
std::vector<PixelArea> without(const PixelArea &area, std::span<const PixelArea> holes);
// What `areas` cover less what `holes` cover.
std::vector<PixelArea> without(std::span<const PixelArea> areas, std::span<const PixelArea> holes);

// What `areas` and `regions` both cover.
std::vector<PixelArea> within(std::span<const PixelArea> areas, std::span<const PixelArea> regions);

} // namespace remote
