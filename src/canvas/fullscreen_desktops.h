#pragma once

#include <cstdint>
#include <optional>
#include <vector>
#include "canvas/desktop.h"
#include "core/geometry.h"

class Server;
class View;

// Whether the screen showing a window that goes fullscreen follows it to the
// desktop it gets, and the window takes the focus.
enum class Follow { screen, none };

// A window fullscreen over other windows gets a desktop of its own beside the
// one it was on, so that desktop keeps the rest as it was; it comes back when
// it leaves fullscreen, by whatever path, because reconcile() works from the
// window's own state (docs/intents/windows/window-management.md).
class FullscreenDesktops {
public:
	explicit FullscreenDesktops(Server &server);

	// `view` is going fullscreen over `covers`. With other windows standing
	// there, or `force`, it moves, its dialogs with it, to a new desktop beside its own,
	// and the screen showing it goes there; alone there with no `force`, or not yet mapped,
	// it goes fullscreen in place. With Follow::none the screens stay where
	// they look and the focus where it is: a restore at login puts the window
	// where it was, and the views as they were saved are its own.
	void enter(View &view, wlr_box covers, Follow follow = Follow::screen, bool force = false);
	// The desktop `view` holds for itself while fullscreen; nullptr for none.
	Desktop *own_desktop(const View &view) const;
	// Its frame.
	std::optional<wlr_box> area(const View &view) const;
	// A window out of fullscreen, or gone, comes back with its dialogs, its
	// desktop goes, and a screen still on it returns to the desktop it came
	// from. Run once a frame.
	void reconcile();

private:
	struct Away {
		uint64_t view = 0; // View::session_id
		DesktopId own{}; // the desktop made for it
		std::optional<DesktopId> home; // the desktop it was on, if any
		Camera home_camera; // where the screen showing it looked from
		int dx = 0, dy = 0; // how far its dialogs moved with it
	};

	const Away *find(const View &view) const;
	View *view_of(uint64_t session_id) const;
	void come_back(const Away &away);

	Server &server_;
	std::vector<Away> away_;
};
