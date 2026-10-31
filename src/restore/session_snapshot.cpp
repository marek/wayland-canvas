#include "restore/session_snapshot.h"

#include <algorithm>
#include <ctime>
#include <map>
#include <memory>
#include <set>

#include "canvas/desktop.h"
#include "core/box.h"
#include "core/server.h"
#include "platform/output.h"
#include "windows/view.h"

namespace restore {

namespace {

// The desktops a fullscreen window made for itself.
std::set<DesktopId> fullscreen_homes(Server &server) {
	std::set<DesktopId> own;
	for (const View *view : server.views) {
		if (const Desktop *desktop = server.canvas.fullscreen_desktops.own_desktop(*view)) {
			own.insert(desktop->id());
		}
	}
	return own;
}

// The box of the window's own geometry: a maximized or fullscreen window's
// is the one it restores to.
wlr_box own_box(const View &view) {
	if (view.mode == WindowMode::normal || wlr_box_empty(&view.saved)) {
		return view.content_box();
	}
	return view.saved;
}

} // namespace

// A window's process: the same number for every window of this snapshot whose view shares its
// client pid, a new one the first time a pid is seen. Opaque and never written out of this run:
// what matters is which windows of the same app share a number, not its value.
std::size_t process_of(std::map<pid_t, std::size_t> &seen, pid_t pid) {
	auto [it, inserted] = seen.try_emplace(pid, seen.size());
	return it->second;
}

std::optional<SavedWindow> saved_window(Server &server, const View &view,
		std::map<pid_t, std::size_t> *processes) {
	wlr_box box = own_box(view);
	if (view.kind() != ViewKind::normal || wlr_box_empty(&box)) {
		return std::nullopt;
	}
	SavedWindow window;
	window.app_id = view.shell_app_id() != nullptr ? view.shell_app_id() : "";
	window.title = view.shell_title() != nullptr ? view.shell_title() : "";
	window.box = box;
	window.mode = view.mode;
	window.minimized = view.minimized;
	if (view.board_seat.has_value()) {
		if (const Desktop *desktop = server.canvas.desktops.find(view.board_seat->desktop)) {
			window.seat = SavedSeat{desktop->number(), view.board_seat->slice};
		}
	}
	window.focused = server.focus.focused_view() == &view;
	if (processes != nullptr) {
		window.process = process_of(*processes, view.client_pid());
	}
	return window;
}

SavedSession snapshot(Server &server) {
	SavedSession session;
	session.saved_at = static_cast<int64_t>(std::time(nullptr));

	std::set<DesktopId> own = fullscreen_homes(server);
	for (const Desktop &desktop : server.canvas.desktops.all()) {
		if (!own.contains(desktop.id())) {
			session.desktops.push_back({.number = desktop.number(), .frame = desktop.frame(),
				.scale = desktop.scale(), .tiling = desktop.tiling()});
		}
	}

	for (const std::unique_ptr<Output> &output : server.outputs) {
		Camera camera = output->overview.active() ? output->overview.home()
			: output->camera.destination();
		session.views.push_back({.output = output->wlr->name, .camera = camera});
	}

	std::map<pid_t, std::size_t> processes;
	for (const View *view : server.views) {
		if (std::optional<SavedWindow> window = saved_window(server, *view, &processes)) {
			session.windows.push_back(std::move(*window));
		}
	}
	return session;
}

} // namespace restore
