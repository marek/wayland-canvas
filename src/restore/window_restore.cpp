#include "restore/window_restore.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "apps/entry_lookup.h"
#include "canvas/desktop.h"
#include "core/config.h"
#include "core/server.h"
#include "restore/app_sessions.h"
#include "restore/relaunch.h"
#include "windows/placement.h"
#include "windows/view.h"

WindowRestore::WindowRestore(Server &server) : server_(server) {}

void WindowRestore::start() {
	const std::optional<restore::SavedSession> &session = server_.session_keeper.brought_back();
	if (!session || session->windows.empty()) {
		return;
	}
	server_.desktop_entries.refresh();
	auto key_of_app = [this](std::string_view app_id) { return key_of(app_id); };
	named_ = restore::NamedStates(server_.app_session_keeper.sessions(), key_of_app);
	places_ = restore::WindowPlaces(session->windows, key_of_app,
		[this](std::string_view key, const restore::SavedWindow &window) {
			return named_.holds(key, window);
		});

	// Each app is relaunched once per process it had: a terminal opens one window a
	// launch, a singleton app folds several windows of one process into the one launch.
	std::vector<RelaunchApp> apps;
	for (const restore::SavedApp &app : places_.apps()) {
		for (std::size_t i = 0; i < app.launches; i++) {
			apps.push_back({.app_id = app.app_id, .token = app.token});
		}
	}
	std::vector<Relaunched> results = relaunch(apps, server_.desktop_entries,
		server_.launches);
	std::vector<bool> launched(places_.apps().size(), false);
	for (std::size_t i = 0; i < apps.size(); i++) {
		if (results[i] == Relaunched::launched) {
			launched[apps[i].token] = true;
			places_.mark_reopened(apps[i].token);
		}
	}
	// An app with several windows that fails some of its launches keeps the places
	// the ones that started can still take; one dropped only when none of them did.
	for (std::size_t i = 0; i < apps.size(); i++) {
		if (results[i] == Relaunched::failed && !launched[apps[i].token]) {
			places_.drop(apps[i].token);
		}
	}
	if (places_.empty()) {
		return;
	}
	active_ = true;
	server_.changed(Change::restore);
	// The windows are not back yet: a write of the changes now would take
	// the canvas without them.
	server_.session_keeper.hold();
	timer_.reset(wl_event_loop_add_timer(server_.loop,
		[](void *data) -> int {
			static_cast<WindowRestore *>(data)->end();
			return 0;
		}, this));
	if (!timer_) {
		// Nothing would end the restore, and the state would stay held.
		end();
		return;
	}
	wl_event_source_timer_update(timer_.get(), config::restore_wait_ms);
}

void WindowRestore::finish() {
	timer_.reset();
	active_ = false;
}

std::string WindowRestore::key_of(std::string_view app_id) const {
	const App *entry = server_.desktop_entries.find(app_id);
	return entry != nullptr ? std::string{entry_id(*entry)} : std::string{app_id};
}

std::optional<restore::Place> WindowRestore::claim(
		View &view, const std::optional<restore::SavedWindow> &named) {
	if (!active_ || view.kind() != ViewKind::normal) {
		return std::nullopt;
	}
	std::optional<restore::Place> place = take_place(view, named);
	if (place.has_value()) {
		server_.changed(Change::restore);
	}
	return place;
}

std::optional<restore::Place> WindowRestore::take_place(
		View &view, const std::optional<restore::SavedWindow> &named) {
	const char *shell_app_id = view.shell_app_id();
	std::string key = key_of(shell_app_id != nullptr ? shell_app_id : "");
	// The app's own name for the window: the place that name gave back.
	if (named.has_value()) {
		if (std::optional<restore::Place> place = places_.take_named(key, *named)) {
			return place;
		}
	}
	const char *shell_title = view.shell_title();
	std::string_view title = shell_title != nullptr ? shell_title : "";
	// The traced launch: the window takes its app's next place whatever its
	// own app id is.
	if (std::optional<RestoreToken> token = server_.launches.restore_for(view.client_pid())) {
		if (std::optional<restore::Place> place = places_.take_traced(*token, title)) {
			return place;
		}
	}
	return places_.take_by_key(key, title);
}

bool WindowRestore::seat(View &view) {
	if (!view.restored.has_value() || !view.restored->window.seat.has_value()) {
		return false;
	}
	const restore::SavedSeat &saved = *view.restored->window.seat;
	Desktop *desktop = server_.canvas.desktops.by_number(saved.desktop);
	if (desktop == nullptr || !desktop->tiling()) {
		return false;
	}
	server_.canvas.seat(view, *desktop, saved.slice);
	return true;
}

void WindowRestore::mapped(View &view) {
	const bool minimized = view.restored->window.minimized;
	const bool focused = view.restored->window.focused;
	restack();
	if (minimized) {
		view.set_minimized(true);
	}
	if (active_) {
		if (complete()) {
			end();
		}
		return;
	}
	// The restore ended while the window was still coming up: everything else
	// is back, so what a fullscreen window covers is known.
	if (view.mode == WindowMode::fullscreen && !minimized) {
		enter_fullscreen(view);
	}
	if (focused && !minimized) {
		server_.focus.focus_view(&view);
	}
	// The focus raised the window, and a fullscreen one its own.
	restack();
	view.restored.reset();
}

bool WindowRestore::complete() const {
	return places_.settled()
		&& std::ranges::none_of(server_.toplevels, [](const std::unique_ptr<View> &view) {
			return view->restored.has_value() && !view->mapped;
		});
}

void WindowRestore::restack() {
	std::vector<View *> restored;
	for (View *view : server_.views) {
		if (view->restored.has_value()) {
			restored.push_back(view);
		}
	}
	std::ranges::sort(restored, {}, [](const View *view) { return view->restored->stack; });
	server_.focus.arrange(restored);
}

void WindowRestore::enter_fullscreen(View &view) {
	server_.canvas.fullscreen_desktops.enter(view, fullscreen_area(view), Follow::none,
		is_remote_screen(view.shell_app_id()));
	view.fit_area();
}

void WindowRestore::end() {
	active_ = false;
	timer_.reset();
	places_.clear();
	named_ = {};
	server_.changed(Change::restore);
	// Every window is back, so what a fullscreen window covers is known.
	std::vector<View *> fullscreen;
	for (View *view : server_.views) {
		if (view->restored.has_value() && view->mode == WindowMode::fullscreen
				&& !view->minimized) {
			fullscreen.push_back(view);
		}
	}
	for (View *view : fullscreen) {
		enter_fullscreen(*view);
	}
	for (View *view : server_.views) {
		if (view->restored.has_value() && view->restored->window.focused && !view->minimized) {
			server_.focus.focus_view(view);
			break;
		}
	}
	// The focus raised its window, and a fullscreen window its own: the
	// saved order is the one that stands.
	restack();
	for (View *view : server_.views) {
		view->restored.reset();
	}
	server_.session_keeper.release();
}
