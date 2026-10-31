#pragma once

#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

#include "remote/pointer_mapper.h"

namespace remote {

using Instant = std::chrono::steady_clock::time_point;

// How far the Mac's screen can run ahead of its window list. The screen shows a change as it
// happens; the list is read every quarter second (POLL_SECONDS of the window-list script) and
// then takes its time to arrive over SSH, longer under load. A second is several polls.
inline constexpr std::chrono::milliseconds list_lag{1000};

// What the updates of the last `list_lag` or two wrote over in one picture, kept to be put back
// (docs/intents/apps/remote-desktops.md, Windows one by one). A window list that arrives after the
// screen has shown a window opening or moving says that what the screen drew there was another
// window's, and the pixels the updates wrote into the windows below were never theirs.
//
// The picture is kept in tiles. A tile is saved whole when it is first written in a span of
// `list_lag`, which is what each of its pixels held before its own first write in that span. Two
// spans are kept, so that the pixels from a second ago are still there when one begins.
class PixelJournal {
public:
	// `pieces`, in the picture's own pixels, are about to be written. `pixels` is the picture,
	// `width` x `height`, row-major with no padding.
	void keep(std::span<const std::uint32_t> pixels, int width, int height, std::span<const PixelArea> pieces,
		Instant now);

	// Puts back, into `pixels`, what `pieces` held before the writes of the last moments, as far
	// as they were kept; the areas it wrote.
	std::vector<PixelArea> restore(std::span<std::uint32_t> pixels, int width, int height,
		std::span<const PixelArea> pieces, Instant now) const;

private:
	static constexpr int tile_size = 64;

	struct Span {
		Instant begin;
		// By tile; empty for a tile never written in the span. The span itself is unused while this has no tiles.
		std::vector<std::vector<std::uint32_t>> tiles;
	};

	// The span a write at `now` belongs to.
	Span &current(Instant now, int tile_count);
	// The oldest kept span that can hold writes of the last `list_lag`, which has `tile` saved.
	const std::vector<std::uint32_t> *saved(std::size_t tile, Instant now) const;

	Span older_;
	Span newer_;
};

} // namespace remote
