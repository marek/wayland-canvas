#pragma once

#include "core/wlr.h"

class Server;

// security-context-v1 (docs/intents/platform/protocols.md): a sandbox engine
// (flatpak) hands the compositor a listening socket, and the clients that
// connect through it are sandboxed. The global filter keeps the privileged
// globals (platform/sandbox.h) from them, and the Xwayland shell from every
// client but the X server.
class SecurityContext {
public:
	explicit SecurityContext(Server &server);
	SecurityContext(const SecurityContext &) = delete;
	SecurityContext &operator=(const SecurityContext &) = delete;

	// Creates the global and installs the filter; every global is judged by
	// it, those created before as well.
	void init();
	// Takes the filter away before the display goes.
	void finish();

	// Whether `client` connected through a security context.
	bool sandboxed(const wl_client *client) const;

private:
	static bool filter(const wl_client *client, const wl_global *global, void *data);

	Server &server_;
	wlr_security_context_manager_v1 *manager_ = nullptr;
};
