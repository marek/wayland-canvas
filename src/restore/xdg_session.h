#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/wlr.h"

class XdgSessions;
class XdgToplevelSession;

// One xdg_session_v1: a client's hold on a session of the protocol
// (docs/intents/workspace/restore-at-login.md), and the handles of the windows
// it named in it. The state itself lives in AppSessionKeeper under the id, so
// it outlives the object; another client taking the session over, or the app
// removing it, leaves the object inert until the app destroys it.
class XdgSession {
public:
	XdgSession(XdgSessions &owner, wl_resource *resource, std::string id);
	XdgSession(const XdgSession &) = delete;
	XdgSession &operator=(const XdgSession &) = delete;
	~XdgSession();

	const std::string &id() const { return id_; }
	wl_client *client() const { return wl_resource_get_client(resource_); }
	XdgSessions &owner() const { return owner_; }
	// False once another client took the session over.
	bool active() const { return active_; }

	void send_created();
	void send_restored();
	// Another client took the session over: it is told, and every window it
	// named goes inert.
	void replaced();

	// A toplevel session of this one came or went; the session tracks them
	// without owning them.
	void adopt(XdgToplevelSession &toplevel);
	void forget(XdgToplevelSession &toplevel);
	// Whether a live window of the session goes by `name`.
	bool has_name(std::string_view name) const;
	// Ends the client with a protocol error of the session's own enum.
	void fail(uint32_t code, const char *why);

	// The requests.
	void add_toplevel(wl_client *client, uint32_t id, wl_resource *toplevel, std::string_view name);
	void restore_toplevel(wl_client *client, uint32_t id, wl_resource *toplevel,
		std::string_view name);
	void remove_toplevel(std::string_view name);
	// Forgets the session as well as ending the object.
	void remove();

private:
	// A new xdg_toplevel_session_v1 for `toplevel` under `name`, or the
	// protocol error the request is.
	void name_toplevel(wl_client *client, uint32_t id, wl_resource *toplevel,
		std::string_view name, bool restoring);

	XdgSessions &owner_;
	wl_resource *resource_;
	std::string id_;
	bool active_ = true;
	std::vector<XdgToplevelSession *> toplevels_;
};
