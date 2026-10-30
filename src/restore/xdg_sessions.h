#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "core/wlr.h"
#include "restore/saved_session.h"
#include "restore/session_holders.h"

class Server;
class View;
class XdgSession;
class XdgToplevelSession;

// The xdg-session-management-v1 global (docs/intents/workspace/
// restore-at-login.md): clients name their windows in sessions and ask for
// them back at the next launch. Owns the objects the protocol makes, which go
// with their resources; what the sessions hold lives in AppSessionKeeper.
class XdgSessions {
public:
	explicit XdgSessions(Server &server);
	XdgSessions(const XdgSessions &) = delete;
	XdgSessions &operator=(const XdgSessions &) = delete;
	~XdgSessions();

	// False (logged) when the global cannot be made.
	bool init();
	// Removes the global before the display goes.
	void finish();

	Server &server() const { return server_; }
	restore::SessionHolders &holders() { return holders_; }

	// The compositor's side: whether a window is named in a live session, so
	// its changes are worth keeping.
	bool tracking() const;
	// Keeps the state of every named window in its session.
	void record();
	// The window is going: its last state is kept.
	void view_gone(const View &view);
	// The window's first commit: the state it asked back through
	// restore_toplevel, and the toplevel session told it is being restored;
	// nullopt for a window that did not or whose name was not known.
	std::optional<restore::SavedWindow> first_commit(const View &view);

	// The objects of the protocol: the one owner, and the way they go.
	XdgToplevelSession &adopt(std::unique_ptr<XdgToplevelSession> toplevel);
	void drop(XdgToplevelSession &toplevel);
	void drop(XdgSession &session);
	// The live handle of `toplevel`, or null for a window in no session.
	XdgToplevelSession *named(const wlr_xdg_toplevel &toplevel) const;

	// The request of xdg_session_manager_v1.
	void get_session(wl_client *client, wl_resource *manager, uint32_t id, uint32_t reason,
		const char *session_id);

private:
	Server &server_;
	wl_global *global_ = nullptr;
	restore::SessionHolders holders_;
	std::vector<std::unique_ptr<XdgSession>> sessions_;
	std::vector<std::unique_ptr<XdgToplevelSession>> toplevels_;
};
