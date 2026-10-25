#pragma once

#include "core/util.h"

class Server;

// keyboard-shortcuts-inhibit-v1 (docs/intents/input/keyboard-and-pointer.md).
// A client that asks has every key while its surface has the keyboard: a
// virtual machine, a remote desktop, a game takes the chords the compositor
// would run. An inhibitor is honoured whenever it is asked for, active
// exactly while its surface is the seat's keyboard focus and suspended
// when the focus moves on.
class ShortcutInhibit {
public:
	explicit ShortcutInhibit(Server &server);
	ShortcutInhibit(const ShortcutInhibit &) = delete;
	ShortcutInhibit &operator=(const ShortcutInhibit &) = delete;

	void init(); // the global and the seat's keyboard focus
	void finish(); // before the seat goes

	// An inhibitor of the seat is active: no chord of the compositor runs.
	bool active() const;

private:
	void handle_new_inhibitor(wlr_keyboard_shortcuts_inhibitor_v1 *inhibitor);
	void handle_focus_change(wlr_seat_keyboard_focus_change_event *event);
	// Activates `inhibitor` when `focus` is its surface, else suspends it.
	static void follow(wlr_keyboard_shortcuts_inhibitor_v1 &inhibitor,
		const wlr_surface *focus);

	Server &server_;
	wlr_keyboard_shortcuts_inhibit_manager_v1 *manager_ = nullptr;
	Listener new_inhibitor_, focus_change_;
};
