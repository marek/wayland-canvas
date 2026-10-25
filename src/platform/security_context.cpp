#include "platform/security_context.h"

#include "core/server.h"
#include "platform/sandbox.h"

SecurityContext::SecurityContext(Server &server) : server_(server) {}

void SecurityContext::init() {
	manager_ = wlr_security_context_manager_v1_create(server_.display);
	wl_display_set_global_filter(server_.display, &SecurityContext::filter, this);
}

void SecurityContext::finish() {
	if (server_.display != nullptr) {
		wl_display_set_global_filter(server_.display, nullptr, nullptr);
	}
	manager_ = nullptr;
}

bool SecurityContext::sandboxed(const wl_client *client) const {
	return manager_ != nullptr
		&& wlr_security_context_manager_v1_lookup_client(manager_, client) != nullptr;
}

bool SecurityContext::filter(const wl_client *client, const wl_global *global, void *data) {
	auto &self = *static_cast<SecurityContext *>(data);
	std::string_view interface = wl_global_get_interface(global)->name;
	if (interface == sandbox::xwayland_shell) {
		wlr_xwayland *xwayland = self.server_.xwm.wlr();
		return xwayland != nullptr && xwayland->server != nullptr
			&& client == xwayland->server->client;
	}
	return !sandbox::privileged(interface) || !self.sandboxed(client);
}
