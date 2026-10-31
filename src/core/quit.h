#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/util.h"

class Server;
class View;

// Ending the session the way a person means to: the quit chord asks first, a
// second press asks every window to close, and the compositor goes once none
// is left (docs/intents/input/keyboard-and-pointer.md). Windows that stay
// open past config::quit_close_wait_ms are counted in a hint, and one more
// press quits at once. The control socket's `quit` does not come here: it is
// immediate, for scripts; its `logout` does, for the power panel.
class Quit {
public:
	explicit Quit(Server &server);
	Quit(const Quit &) = delete;
	Quit &operator=(const Quit &) = delete;

	// A press of a quit chord, `chord` as the hint names it. The first asks;
	// the second within config::quit_confirm_ms closes the windows; once
	// windows were left open, the next quits at once.
	void press(std::string_view chord);
	// A log out someone else already confirmed (the power panel): closes the
	// windows at once, after saving the session's state with the next login's
	// switch `reopen` when the question gave one. Called again once windows
	// were left open, it quits at once.
	void logout(std::optional<bool> reopen = std::nullopt);
	// A window went (Server::view_gone): the session ends when it was the
	// last while the windows are being closed.
	void view_gone(const View &gone);
	// True from the moment windows are asked to close until the session ends, or until the ask
	// lapses with windows left open and the session runs on: what the control socket's state
	// reports as `ending`.
	bool ending() const { return state_ == State::closing || state_ == State::stuck; }
	void finish(); // releases the timer before the display goes

private:
	enum class State {
		idle,
		asked,   // the hint is up: a press now closes the windows
		closing, // the windows were asked; the session ends when none is left
		stuck,   // some stayed open and the hint counted them: a press quits
	};

	void close_windows(std::string_view chord, std::optional<bool> reopen);
	void windows_stayed();
	void quit_now();
	void rest();
	void arm(int ms);
	int open_windows(const View *except) const;
	std::string stuck_text() const;

	Server &server_;
	State state_ = State::idle;
	std::string chord_; // the press the hint names; empty for a log out
	bool took_ending_ = false; // this log out froze the state: a lapse thaws it
	EventSourcePtr timer_;
};
