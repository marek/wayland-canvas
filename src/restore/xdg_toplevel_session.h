#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/util.h"
#include "core/wlr.h"
#include "restore/saved_session.h"

class View;
class XdgSession;
class XdgSessions;

// One xdg_toplevel_session_v1: the handle of a window the app named in its
// session (docs/intents/workspace/restore-at-login.md). It follows its window
// until the window or the session goes, then is inert until the app destroys
// it; the state kept under the name outlives it.
class XdgToplevelSession {
public:
	// `pending` when the window asked, through restore_toplevel, for the state
	// the session holds under `name`: it is told at its first commit.
	XdgToplevelSession(XdgSessions &owner, XdgSession &session, wl_resource *resource,
		wlr_xdg_toplevel *toplevel, std::string name, bool pending);
	XdgToplevelSession(const XdgToplevelSession &) = delete;
	XdgToplevelSession &operator=(const XdgToplevelSession &) = delete;
	~XdgToplevelSession();

	const std::string &name() const { return name_; }
	// The session or the window is gone: nothing is tracked.
	bool inert() const { return session_ == nullptr; }
	XdgSessions &owner() const { return owner_; }
	wlr_xdg_toplevel *toplevel() const { return toplevel_; }
	// Whether `view` is this one's window.
	bool of(const View &view) const;

	// The window's first commit: a window that asked for its state back is
	// told it is being restored, and gets it; nullopt for any other.
	std::optional<restore::SavedWindow> first_commit();
	// The window's state as it is now, kept in the session under the name.
	void record() const;

	// The session was replaced or forgot the name: nothing is tracked.
	void make_inert();
	// The session is destroying itself and has let go of this one already.
	void detach();

	// The request: the window goes by another name.
	void rename(std::string_view name);

private:
	void handle_toplevel_destroy();
	View *view() const;

	XdgSessions &owner_;
	XdgSession *session_;
	wl_resource *resource_;
	wlr_xdg_toplevel *toplevel_;
	std::string name_;
	bool pending_;
	Listener toplevel_destroy_;
};
