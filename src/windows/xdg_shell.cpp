#include "windows/xdg_shell.h"

#include <array>
#include <memory>

#include "core/config.h"
#include "core/server.h"
#include "windows/popup.h"
#include "windows/toplevel_icon.h"
#include "windows/view_xdg.h"

void XdgShell::init() {
	wlr_xdg_shell *shell = wlr_xdg_shell_create(server_.display, 6);
	new_toplevel_.connect<&XdgShell::handle_new_toplevel>(shell->events.new_toplevel, this);
	new_popup_.connect<&XdgShell::handle_new_popup>(shell->events.new_popup, this);

	wlr_xdg_toplevel_icon_manager_v1 *icons = wlr_xdg_toplevel_icon_manager_v1_create(
		server_.display, 1);
	auto sizes = std::to_array(config::toplevel_icon_sizes); // the call takes a mutable pointer
	wlr_xdg_toplevel_icon_manager_v1_set_sizes(icons, sizes.data(), sizes.size());
	set_icon_.connect<&XdgShell::handle_set_icon>(icons->events.set_icon, this);
}

void XdgShell::finish() {
	new_toplevel_.disconnect();
	new_popup_.disconnect();
	set_icon_.disconnect();
}

void XdgShell::handle_new_toplevel(wlr_xdg_toplevel *toplevel) {
	server_.toplevels.push_back(std::make_unique<XdgView>(server_, toplevel));
}

void XdgShell::handle_new_popup(wlr_xdg_popup *popup) {
	server_.popups.push_back(std::make_unique<Popup>(server_, popup));
}

void XdgShell::handle_set_icon(wlr_xdg_toplevel_icon_manager_v1_set_icon_event *event) {
	// A toplevel the client already destroyed has no surface left to name a view by.
	if (event->toplevel == nullptr || event->toplevel->base == nullptr) {
		return;
	}
	XdgView *view = XdgView::from_surface(event->toplevel->base->surface);
	if (view == nullptr) {
		return;
	}
	view->icon.ask(event->icon != nullptr ? ToplevelIcon::copy_of(*event->icon) : std::nullopt);
}
