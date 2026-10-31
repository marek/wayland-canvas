#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/util.h"
#include "restore/window_places.h"

class Server;
class View;

// The windows' side of restore at login
// (docs/intents/workspace/restore-at-login.md): the apps of the session a
// login brings back are relaunched, and each window that comes up takes the
// place of one saved window. The restore lasts until every app it relaunched
// has its windows back and every place a name of the protocol holds is taken,
// or, when it relaunched none, every place has its window, or
// config::restore_wait_ms has passed; the places left are then dropped. With
// nothing brought back it does nothing.
class WindowRestore {
public:
	explicit WindowRestore(Server &server);
	WindowRestore(const WindowRestore &) = delete;
	WindowRestore &operator=(const WindowRestore &) = delete;

	// Relaunches the saved apps and keeps their places for the windows. After
	// the canvas restore has put the desktops back, before any client can map
	// a window.
	void start();
	// Releases the timer before the display goes.
	void finish();

	// Whether a restore lasts, and the keys of the saved apps that have a place
	// no window has taken yet: what the control socket reports.
	bool active() const { return active_; }
	std::vector<std::string> waiting() const { return places_.waiting(); }

	// A window's first commit, before it is placed: the place it takes, by the
	// rules of the matching (docs/intents/workspace/restore-at-login.md), or
	// none while no restore lasts, for a dialog and for a window no place
	// waits for. This is the one entry point of the matching: `named` is the
	// state the app's own name for the window gave back, if it asked for one,
	// and its place goes first.
	std::optional<restore::Place> claim(
		View &view, const std::optional<restore::SavedWindow> &named);

	// A restored window that is mapping takes the slice it held on the tiled
	// desktop with the saved number. False, and nothing done, when it held
	// none or that desktop is gone or no longer tiles: it joins a board by
	// the new-window rule then (docs/intents/canvas/desktops.md).
	bool seat(View &view);

	// A window that took a place has mapped and is placed: it takes its seat
	// in the saved stacking order, goes to the shelf when it was minimized, and
	// the restore ends when this was the last window it waited for. One that
	// maps after the restore ended is put back as end() would have, a
	// fullscreen one on a desktop of its own.
	void mapped(View &view);

private:
	// The key an app id goes by in the places: its desktop entry's id, else
	// the app id itself.
	std::string key_of(std::string_view app_id) const;
	// The place `claim` gives `view`, by the rules in the order they apply.
	std::optional<restore::Place> take_place(
		View &view, const std::optional<restore::SavedWindow> &named);
	// Whether a name of the protocol, in a session of an app found by `key`,
	// holds the state of `window`: its app asks for the window back.
	bool name_holds(std::string_view key, const restore::SavedWindow &window) const;
	// The places that hold the restore are taken (WindowPlaces::settled) and
	// every window that took a place has mapped.
	bool complete() const;
	// The restored windows that are up take the places among them that the
	// saved stacking order gives them, the windows that are not restored
	// staying where they are.
	void restack();
	// A window restored fullscreen goes over the others on a desktop of its
	// own, the screens staying where the saved views put them.
	void enter_fullscreen(View &view);
	// The restore is over: the places left are dropped, the windows that were
	// fullscreen over others take desktops of their own, the window that had
	// the focus takes it, and the state is kept current again.
	void end();

	Server &server_;
	restore::WindowPlaces places_;
	bool active_ = false;
	EventSourcePtr timer_;
};
