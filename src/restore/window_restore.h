#pragma once

#include <optional>

#include "core/util.h"
#include "restore/window_places.h"

class Server;
class View;

// The windows' side of restore at login
// (docs/intents/workspace/restore-at-login.md): the apps of the session a
// login brings back are relaunched, and each window that comes up takes the
// place of one saved window. The restore lasts until every place has its window
// or config::restore_wait_ms has passed; the places left are then dropped. With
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

	// A window's first commit, before it is placed: the place it takes, by the
	// rules of the matching (docs/intents/workspace/restore-at-login.md), or
	// none while no restore lasts, for a dialog and for a window no place
	// waits for. This is the one entry point of the matching: the rule that
	// gives a window the place its app's own name for it asks for goes first
	// here.
	std::optional<restore::Place> claim(View &view);

	// A restored window that is mapping takes the slice it held on the tiled
	// desktop with the saved number. False, and nothing done, when it held
	// none or that desktop is gone or no longer tiles: it joins a board by
	// today's rules then.
	bool seat(View &view);

	// A window that took a place has mapped and is placed: it takes its seat
	// in the saved stacking order, goes to the shelf when it was minimized, and
	// the restore ends when this was the last window it waited for.
	void mapped(View &view);

private:
	// The key an app id goes by in the places: its desktop entry's id, else
	// the app id itself.
	std::string key_of(std::string_view app_id) const;
	// Every place has its window and every window that took one has mapped.
	bool complete() const;
	// The restored windows that are up take the places among them that the
	// saved stacking order gives them, the windows that are not restored
	// staying where they are.
	void restack();
	// The restore is over: the places left are dropped, the windows that were
	// fullscreen over others take desktops of their own, the window that had
	// the focus takes it, and the state is kept current again.
	void end();

	Server &server_;
	restore::WindowPlaces places_;
	bool active_ = false;
	EventSourcePtr timer_;
};
