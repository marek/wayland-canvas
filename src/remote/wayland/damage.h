#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include "remote/wayland/types.h"

namespace remote::wl {

// The rectangles of a picture that changed: a buffer's share not yet copied
// into it, or what a commit reports. Past `max_rects` they become their
// bounding box, so the list stays short under a stream of small updates.
class Damage {
public:
	static constexpr std::size_t max_rects = 16;

	// Added clipped to `bounds` (0, 0, width, height); an empty rectangle adds nothing.
	void add(Rect rect, Size bounds);
	void add(std::span<const Rect> rects, Size bounds);
	void add_all(Size bounds);
	void clear() { rects_.clear(); }

	bool empty() const { return rects_.empty(); }
	std::span<const Rect> rects() const { return rects_; }

private:
	std::vector<Rect> rects_;
};

} // namespace remote::wl
