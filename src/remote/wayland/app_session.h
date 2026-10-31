#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "remote/wayland/display.h"
#include "remote/wayland/protocol.h"

namespace remote::wl {

class AppSessionEvents {
public:
	virtual ~AppSessionEvents() = default;
	// The compositor made a new session, which is what a later run asks for by this id.
	virtual void session_created(std::string_view id) = 0;
};

// One session of xdg-session-management-v1: the compositor keeps the state of each toplevel named
// in it, and gives it back to a toplevel of the same name in a later run that asks for the
// session by its id (docs/intents/workspace/restore-at-login.md). A name is given before the
// toplevel's first commit.
class AppSession {
public:
	// Asks for the session `id` names, or a new one when `id` is empty or the compositor knows
	// none by it; null when the compositor offers no sessions. The events outlive the session.
	static std::unique_ptr<AppSession> open(Display &display, std::string_view id,
		AppSessionEvents &events);
	~AppSession();
	AppSession(const AppSession &) = delete;
	AppSession &operator=(const AppSession &) = delete;

	// Names `toplevel` in the session; the window's state is kept until the caller destroys the
	// returned object, and given back when the session was asked for by an id that holds the
	// name. Null when the session has been taken over by another client. A raw pointer, since
	// a ToplevelSessionPtr in a signature has internal linkage (the destroy function is static).
	xdg_toplevel_session_v1 *name(xdg_toplevel *toplevel, std::string_view name);

private:
	AppSession(AppSessionEvents &events, bool restoring);

	static const xdg_session_v1_listener listener;
	static const xdg_toplevel_session_v1_listener toplevel_listener;

	AppSessionEvents &events_;
	// Whether an id was asked for, so a name is asked back rather than added
	bool restoring_;
	bool replaced_ = false;
	AppSessionPtr session_;
};

} // namespace remote::wl
