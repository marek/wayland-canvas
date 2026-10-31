#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "remote/glib_async.h"
#include "remote/mac/classification.h"
#include "remote/mac/window_list.h"
#include "remote/popup_stacks.h"
#include "remote/remote_popup.h"
#include "remote/wayland/display.h"
#include "remote/wayland/window.h"
#include "remote/window_cut.h"

namespace remote {

// The Mac's menus and tooltips as the popups of its windows (docs/intents/apps/remote-desktops.md,
// Windows one by one), made from each window list and each picture of the screen.
//
// - A window's popups are a stack: the first hangs on the window, each next on the one before, in the
//   order the Mac lists them back to front. A popup opens once what it hangs on is placed, and the
//   stack closes from the top down.
// - A popup opens where the Mac put it, relative to what it hangs on. One that moved or resized on
//   the Mac, or whose parent was drawn differently, is made again, with the ones above it.
// - A menu opens holding the grab of the press that came a moment before; with none it opens with no
//   grab. A tooltip never grabs.
// - A popup the compositor ended is not opened again while the Mac lists it, nor are the ones above it.
class MacPopups : public RemotePopupEvents {
public:
	// The window popups of Mac window `id` hang on: null when none is open or it is not drawn yet.
	using Parents = std::function<const wl::Window *(std::int64_t id)>;

	// Everything the arguments name outlives this object.
	MacPopups(wl::Display &display, const WindowCut &cut, const RemotePopupInput &input, Parents parents);
	MacPopups(const MacPopups &) = delete;
	MacPopups &operator=(const MacPopups &) = delete;

	// The popups the latest list has. Nothing opens or closes until `apply`.
	void listed(const mac::WindowList &list, const mac::Classification &classes);

	// Closes the popups that are no longer wanted, and opens what waits for a parent that is placed
	// now: one popup of each stack, the next on its placing.
	void apply();

	// Shows what changed in an open popup's picture; false when `change` is not of one.
	bool show(const WindowChange &change);

	// Closes every popup, top down.
	void close_all();

private:
	using Stack = std::vector<std::unique_ptr<RemotePopup>>;

	void popup_placed(std::int64_t) override { settle(); }
	void popup_dismissed(std::int64_t id) override;
	// Applies after the call that asked for it is over.
	void settle();

	// Where the popup `popup` opens when it hangs on `under`, which is drawn as `layout`; nothing while
	// either has no picture or `under` is not placed yet.
	std::optional<PopupPlace> place_of(std::int64_t under, const wl::Layout &layout, std::int64_t popup) const;
	// How many of the popups of the stack hanging on window `parent` are what the Mac lists now, in
	// the place it lists them.
	std::size_t kept(std::int64_t parent, const Stack &stack) const;
	// Opens the next popup of the stack hanging on window `parent` that the Mac lists, when it can.
	void open_next(std::int64_t parent, const std::vector<WantedPopup> &wanted);
	RemotePopup *find(std::int64_t id) const;

	wl::Display &display_;
	const WindowCut &cut_;
	RemotePopupInput input_;
	Parents parents_;
	PopupStacks wanted_;
	// The ids the compositor ended that the Mac still lists
	std::set<std::int64_t> dismissed_;
	Timer settling_;
	// By the id of the window each stack hangs on; no empty stack
	std::map<std::int64_t, Stack> open_;
};

} // namespace remote
