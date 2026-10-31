#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "remote/mac/classification.h"
#include "remote/mac/window_list.h"

// Which popups the Mac lists hang on which window, in the order they open (docs/intents/apps/remote-desktops.md,
// Windows one by one). Nothing here links wlroots.
namespace remote {

// The most popups one window's stack holds: the ones above are not opened.
inline constexpr std::size_t max_popup_depth = 8;

struct WantedPopup {
	// The Mac's window id of the menu or tooltip.
	std::int64_t id = 0;
	// A menu takes the grab of the press that opened it; a tooltip never does.
	bool grabs = true;

	constexpr bool operator==(const WantedPopup &) const = default;
};

// By the id of the window the classification gives as the parent. Each stack runs back to front as
// the list gives it, so every popup lies on the one before it: a submenu on its menu, a tooltip on
// the menu it points at, and it ends at `max_popup_depth`. A parent with no popup has no entry.
using PopupStacks = std::map<std::int64_t, std::vector<WantedPopup>>;

PopupStacks popup_stacks(const mac::WindowList &list, const mac::Classification &classes);

} // namespace remote
