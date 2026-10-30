#include "restore/canvas_restore.h"

#include <memory>
#include <ranges>
#include <vector>

#include "canvas/desktop.h"
#include "core/server.h"
#include "platform/output.h"

CanvasRestore::CanvasRestore(Server &server) : server_(server) {}

void CanvasRestore::start() {
	const std::optional<restore::SavedSession> &session = server_.session_keeper.brought_back();
	if (!session) {
		return;
	}
	// A screen already up has made a desktop of its own; the saved desktops
	// replace what the start-up made.
	std::vector<DesktopId> started;
	for (const Desktop &desktop : server_.canvas.desktops.all()) {
		started.push_back(desktop.id());
	}
	for (DesktopId id : started) {
		server_.canvas.remove_desktop(id);
	}
	// Each is made topmost, so the saved order, topmost first, is made last
	// first.
	for (const restore::SavedDesktop &saved : std::views::reverse(session->desktops)) {
		Desktop &desktop = server_.canvas.desktops.create_numbered(saved.number, saved.frame,
			saved.scale);
		server_.canvas.set_tiling(desktop.id(), saved.tiling);
	}
	for (const restore::SavedView &view : session->views) {
		views_.emplace(view.output, view.camera);
	}
	for (const std::unique_ptr<Output> &output : server_.outputs) {
		server_.outputs.start_view(*output);
	}
}

std::optional<Camera> CanvasRestore::take_view(std::string_view name) {
	auto found = views_.find(name);
	if (found == views_.end()) {
		return std::nullopt;
	}
	Camera camera = found->second;
	views_.erase(found);
	return camera;
}
