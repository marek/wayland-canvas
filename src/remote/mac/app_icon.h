#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

#include "remote/mac/window_list.h"
#include "remote/wayland/types.h"

// What the Mac's app-icon script prints (docs/intents/apps/remote-desktops.md, A Mac): an app's
// icon at each size asked for, read into the buffers a window's icon is made of. Nothing here
// links wlroots.
namespace remote::mac {

// An app's icon in each size asked for, as premultiplied ARGB, the pixels owned here so that
// what icons() points at lasts as long as the set.
class IconSet {
public:
	// `pixels[i]` is the `sizes[i]` x `sizes[i]` icon, one pixel per word.
	IconSet(std::span<const int> sizes, std::vector<std::vector<std::uint32_t>> pixels);
	// A move keeps each buffer where it was, so the spans stay good; a copy would point at the
	// original's.
	IconSet(IconSet &&) = default;
	IconSet &operator=(IconSet &&) = default;
	IconSet(const IconSet &) = delete;
	IconSet &operator=(const IconSet &) = delete;

	// One icon per size, in the order the sizes were asked for, for wl::Window::set_icon.
	std::span<const wl::Icon> icons() const { return icons_; }

private:
	std::vector<std::vector<std::uint32_t>> pixels_;
	std::vector<wl::Icon> icons_;
};

// Reads the line the script printed when asked for `sizes`: `{"ok": true, "icons": [{"size":
// 32, "rgba": "<base64>"}, ...]}`, each size once, each icon its size x size pixels of
// premultiplied RGBA bytes. A colour channel above its alpha is brought down to it. A line that
// is not that, holds a size that was not asked for or lacks one that was, or has bytes that are
// not exactly the base64 of its icon is refused whole; so is the script's own refusal, the
// reason it gave becoming the reason here.
std::expected<IconSet, Refused> parse_app_icon(std::string_view line, std::span<const int> sizes);

} // namespace remote::mac
