#include "restore/window_restore.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "apps/entry_lookup.h"
#include "canvas/desktop.h"
#include "core/config.h"
#include "core/server.h"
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
	places_ = restore::WindowPlaces(session->windows,
		[this](std::string_view app_id) { return key_of(app_id); });

	std::vector<RelaunchApp> apps;
	for (const restore::SavedApp &app : places_.apps()) {
		apps.push_back({.app_id = app.app_id, .token = app.token});
	}
	std::vector<Relaunched> results = relaunch(apps, server_.desktop_entries,
		server_.launches);
	for (std::size_t i = 0; i < apps.size(); i++) {
		if (results[i] == Relaunched::failed) {
			places_.drop(apps[i].token);
		}
	}
	if (places_.empty()) {
		return;
	}
	active_ = true;
	// The windows are not back yet: a write of the changes now would take
	// the canvas without them.
	server_.session_keeper.hold();
	timer_.reset(wl_event_loop_add_timer(server_.loop,
		[](void *data) -> int {
			static_cast<WindowRestore *>(data)->end();
			return 0;
		}, this));
	if (timer_) {
		wl_event_source_timer_update(timer_.get(), config::restore_wait_ms);
	}
}

void WindowRestore::finish() {
	timer_.reset();
	active_ = false;
}

std::string WindowRestore::key_of(std::string_view app_id) const {
	const App *entry = server_.desktop_entries.find(app_id);
	return entry != nullptr ? std::string{entry_id(*entry)} : std::string{app_id};
}

std::optional<restore::Place> WindowRestore::claim(View &view) {
	if (!active_ || view.kind() != ViewKind::normal) {
		return std::nullopt;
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
	const char *shell_app_id = view.shell_app_id();
	return places_.take_by_key(key_of(shell_app_id != nullptr ? shell_app_id : ""), title);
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
	stack(view);
	if (minimized) {
		view.set_minimized(true);
	}
	if (active_) {
		if (complete()) {
			end();
		}
		return;
	}
	// The restore ended while the window was still coming up.
	if (focused && !minimized) {
		server_.focus.focus_view(&view);
	}
	view.restored.reset();
}

bool WindowRestore::complete() const {
	return places_.empty()
		&& std::ranges::none_of(server_.toplevels, [](const std::unique_ptr<View> &view) {
			return view->restored.has_value() && !view->mapped;
		});
}

void WindowRestore::stack(View &view) {
	std::vector<View *> &views = server_.views;
	std::erase(views, &view);
	// Below the restored windows that stood above it, above those that stood
	// below it; the topmost when none is up.
	std::size_t at = 0;
	for (std::size_t i = 0; i < views.size(); i++) {
		if (!views[i]->restored.has_value()) {
			continue;
		}
		if (views[i]->restored->stack > view.restored->stack) {
			at = i;
			break;
		}
		at = i + 1;
	}
	views.insert(views.begin() + static_cast<std::ptrdiff_t>(at), &view);
}

void WindowRestore::end() {
	active_ = false;
	timer_.reset();
	places_.clear();
	// Every window is back, so what a fullscreen window covers is known.
	std::vector<View *> fullscreen;
	for (View *view : server_.views) {
		if (view->restored.has_value() && view->mode == WindowMode::fullscreen
				&& !view->minimized) {
			fullscreen.push_back(view);
		}
	}
	for (View *view : fullscreen) {
		server_.canvas.fullscreen_desktops.enter(*view, fullscreen_area(*view));
		view->fit_area();
	}
	for (View *view : server_.views) {
		if (view->restored.has_value() && view->restored->window.focused && !view->minimized) {
			server_.focus.focus_view(view);
			break;
		}
	}
	for (View *view : server_.views) {
		view->restored.reset();
	}
	server_.session_keeper.release();
}
