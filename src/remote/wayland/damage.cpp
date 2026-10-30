#include "remote/wayland/damage.h"
#include <algorithm>

namespace remote::wl {

namespace {

Rect clipped(Rect rect, Size bounds) {
	int left = std::max(rect.x, 0), top = std::max(rect.y, 0);
	int right = std::min(rect.x + rect.width, bounds.width);
	int bottom = std::min(rect.y + rect.height, bounds.height);
	return {left, top, right - left, bottom - top};
}

Rect bounding(Rect a, Rect b) {
	int left = std::min(a.x, b.x), top = std::min(a.y, b.y);
	int right = std::max(a.x + a.width, b.x + b.width);
	int bottom = std::max(a.y + a.height, b.y + b.height);
	return {left, top, right - left, bottom - top};
}

} // namespace

void Damage::add(Rect rect, Size bounds) {
	rect = clipped(rect, bounds);
	if (rect.empty()) {
		return;
	}
	if (rects_.size() < max_rects) {
		rects_.push_back(rect);
		return;
	}
	Rect all = rect;
	for (const Rect &known : rects_) {
		all = bounding(all, known);
	}
	rects_.assign(1, all);
}

void Damage::add(std::span<const Rect> rects, Size bounds) {
	for (const Rect &rect : rects) {
		add(rect, bounds);
	}
}

void Damage::add_all(Size bounds) {
	rects_.clear();
	add(Rect{0, 0, bounds.width, bounds.height}, bounds);
}

} // namespace remote::wl
