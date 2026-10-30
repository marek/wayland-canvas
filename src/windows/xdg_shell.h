#pragma once

#include "core/util.h"

class Server;

// The xdg-shell global: every toplevel a client makes through it becomes a
// view of the server, and every popup a popup. The icons clients give their
// toplevels (xdg-toplevel-icon-v1) come through it too.
class XdgShell {
public:
	explicit XdgShell(Server &server) : server_(server) {}
	XdgShell(const XdgShell &) = delete;
	XdgShell &operator=(const XdgShell &) = delete;

	// Creates the globals; needs the Wayland display.
	void init();
	// Stops listening, before the display goes.
	void finish();

private:
	void handle_new_toplevel(wlr_xdg_toplevel *toplevel);
	void handle_new_popup(wlr_xdg_popup *popup);
	void handle_set_icon(wlr_xdg_toplevel_icon_manager_v1_set_icon_event *event);

	Server &server_;
	Listener new_toplevel_, new_popup_, set_icon_;
};
