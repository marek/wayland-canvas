#include "core/quit.h"

#include <algorithm>
#include <format>
#include <vector>

#include "core/config.h"
#include "core/server.h"

Quit::Quit(Server &server) : server_(server) {}

void Quit::press(std::string_view chord) {
	switch (state_) {
	case State::idle:
		chord_.assign(chord);
		state_ = State::asked;
		server_.hint.set(std::format("Press {} again to quit", chord_), config::quit_confirm_ms);
		arm(config::quit_confirm_ms);
		return;
	case State::asked:
		close_windows(chord, std::nullopt);
		return;
	case State::closing:
		return; // the windows were asked; the end comes with the last of them
	case State::stuck:
		quit_now();
		return;
	}
}

void Quit::logout(std::optional<bool> reopen) {
	switch (state_) {
	case State::idle:
	case State::asked:
		close_windows({}, reopen);
		return;
	case State::closing:
		return;
	case State::stuck:
		quit_now();
		return;
	}
}

void Quit::close_windows(std::string_view chord, std::optional<bool> reopen) {
	// The state is saved before any window is asked, and frozen from here on:
	// the windows closing are not what the session ended with.
	took_ending_ = server_.session_keeper.end(reopen);
	chord_.assign(chord);
	if (open_windows(nullptr) == 0) {
		quit_now();
		return;
	}
	state_ = State::closing;
	server_.hint.set({});
	// A window may go, and with it the entry, while it is being closed.
	std::vector<View *> windows = server_.views;
	for (View *view : windows) {
		view->close();
	}
	arm(config::quit_close_wait_ms);
}

void Quit::view_gone(const View &gone) {
	if (state_ == State::closing && open_windows(&gone) == 0) {
		quit_now();
	}
}

void Quit::windows_stayed() {
	state_ = State::stuck;
	server_.hint.set(stuck_text(), config::quit_confirm_ms);
	arm(config::quit_confirm_ms);
}

std::string Quit::stuck_text() const {
	int open = open_windows(nullptr);
	std::string again = chord_.empty() ? "Log out again" : std::format("Press {} again", chord_);
	return std::format("{} {} still open. {} to quit now.", open,
		open == 1 ? "window is" : "windows are", again);
}

void Quit::quit_now() {
	rest();
	wl_display_terminate(server_.display);
}

// Back to waiting for a first press.
void Quit::rest() {
	state_ = State::idle;
	timer_.reset();
}

void Quit::arm(int ms) {
	if (!timer_) {
		timer_.reset(wl_event_loop_add_timer(server_.loop,
			[](void *data) -> int {
				auto *quit = static_cast<Quit *>(data);
				if (quit->state_ == State::closing) {
					if (quit->open_windows(nullptr) == 0) {
						quit->quit_now();
					} else {
						quit->windows_stayed();
					}
				} else {
					// A log out that did not complete ends nothing: the state
					// is kept current again.
					if (quit->state_ == State::stuck && quit->took_ending_) {
						quit->took_ending_ = false;
						quit->server_.session_keeper.resume();
					}
					quit->state_ = State::idle;
				}
				return 0;
			}, this));
	}
	if (timer_) {
		wl_event_source_timer_update(timer_.get(), ms);
	}
}

int Quit::open_windows(const View *except) const {
	return static_cast<int>(std::ranges::count_if(server_.views,
		[&](const View *view) { return view != except; }));
}

void Quit::finish() {
	timer_.reset();
	state_ = State::idle;
}
