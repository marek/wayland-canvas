#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/box.h"
#include "core/geometry.h"
#include "core/wlr.h"
#include "windows/window_mode.h"

// What a login can bring back (docs/intents/workspace/restore-at-login.md):
// the desktops, each screen's view and the windows of a session, as one JSON
// document. Free of the live canvas: the snapshot (restore/session_snapshot.h)
// fills one from it, and a restore reads one.
namespace restore {

// The version `to_json` writes and `from_json` reads; a file of another
// version is one that cannot be read.
inline constexpr int format_version = 1;

struct SavedDesktop {
	int number = 0;
	wlr_box frame{}; // canvas coordinates
	double scale = 1;
	bool tiling = false;

	bool operator==(const SavedDesktop &) const = default;
};

// One output's camera, found again by the output's name.
struct SavedView {
	std::string output;
	Camera camera;

	bool operator==(const SavedView &) const = default;
};

// A tiled window's seat on a board: its desktop's number and its slice.
struct SavedSeat {
	int desktop = 0;
	Slice slice;

	bool operator==(const SavedSeat &) const = default;
};

struct SavedWindow {
	// The app id, or an X11 window's class: the name its desktop entry goes by.
	std::string app_id;
	std::string title;
	// The window's own geometry on the canvas; a maximized or fullscreen
	// window's is the box it restores to.
	wlr_box box{};
	WindowMode mode = WindowMode::normal;
	bool minimized = false;
	std::optional<SavedSeat> seat; // on a tiled desktop's board
	bool focused = false;
	// Which of its app's own processes drew it, so a restore relaunches the
	// app once for each distinct one rather than once for all its windows: a
	// window on its own in `process` 0 and 1 are two terminals: each needs its
	// own launch. Two sharing one are two windows the same launch opened on
	// its own, as a mail app might an inbox and a compose window.
	std::size_t process = 0;

	bool operator==(const SavedWindow &) const = default;
};

struct SavedSession {
	int64_t saved_at = 0; // seconds since the epoch
	std::vector<SavedDesktop> desktops; // topmost first; a session read back has one at least
	std::vector<SavedView> views;
	// The windows that are not dialogs, in stacking order, topmost first.
	std::vector<SavedWindow> windows;
	// The answer to the log out question "reopen these windows next time",
	// kept with the state at that log out for the next login alone; none when
	// the session ended without one.
	std::optional<bool> reopen;

	bool operator==(const SavedSession &) const = default;
};

// The document's text.
std::string to_json(const SavedSession &session);

// A time in seconds since the epoch as the control socket reports it:
// ISO 8601 in the local zone, with its offset ("2026-10-30T10:15:00-04:00").
std::string iso_time(int64_t seconds);

// The session `text` holds. Every field is checked: the error names the
// first one that fails and why.
std::expected<SavedSession, std::string> from_json(std::string_view text);

} // namespace restore
