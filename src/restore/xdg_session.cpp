#include "restore/xdg_session.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "core/server.h"
#include "restore/xdg_sessions.h"
#include "restore/xdg_toplevel_session.h"
#include "xdg-session-management-v1-protocol.h"

namespace {

XdgSession &self_of(wl_resource *resource) {
	return *static_cast<XdgSession *>(wl_resource_get_user_data(resource));
}

void handle_destroy_request(wl_client *, wl_resource *resource) {
	wl_resource_destroy(resource);
}

void handle_remove_request(wl_client *, wl_resource *resource) {
	self_of(resource).remove();
}

void handle_add_toplevel_request(wl_client *client, wl_resource *resource, uint32_t id,
		wl_resource *toplevel, const char *name) {
	self_of(resource).add_toplevel(client, id, toplevel, name);
}

void handle_restore_toplevel_request(wl_client *client, wl_resource *resource, uint32_t id,
		wl_resource *toplevel, const char *name) {
	self_of(resource).restore_toplevel(client, id, toplevel, name);
}

void handle_remove_toplevel_request(wl_client *, wl_resource *resource, const char *name) {
	self_of(resource).remove_toplevel(name);
}

const struct xdg_session_v1_interface implementation = {
	.destroy = handle_destroy_request,
	.remove = handle_remove_request,
	.add_toplevel = handle_add_toplevel_request,
	.restore_toplevel = handle_restore_toplevel_request,
	.remove_toplevel = handle_remove_toplevel_request,
};

void handle_resource_destroyed(wl_resource *resource) {
	XdgSession &self = self_of(resource);
	self.owner().drop(self);
}

} // namespace

XdgSession::XdgSession(XdgSessions &owner, wl_resource *resource, std::string id)
	: owner_(owner), resource_(resource), id_(std::move(id)) {
	wl_resource_set_implementation(resource_, &implementation, this, handle_resource_destroyed);
}

XdgSession::~XdgSession() {
	for (XdgToplevelSession *toplevel : std::exchange(toplevels_, {})) {
		toplevel->detach();
	}
	owner_.holders().release(id_, this);
}

void XdgSession::send_created() {
	xdg_session_v1_send_created(resource_, id_.c_str());
}

void XdgSession::send_restored() {
	xdg_session_v1_send_restored(resource_);
}

void XdgSession::replaced() {
	active_ = false;
	for (XdgToplevelSession *toplevel : std::exchange(toplevels_, {})) {
		toplevel->detach();
	}
	xdg_session_v1_send_replaced(resource_);
}

void XdgSession::adopt(XdgToplevelSession &toplevel) {
	toplevels_.push_back(&toplevel);
}

void XdgSession::forget(XdgToplevelSession &toplevel) {
	std::erase(toplevels_, &toplevel);
}

bool XdgSession::has_name(std::string_view name) const {
	return std::ranges::any_of(toplevels_, [name](const XdgToplevelSession *toplevel) {
		return toplevel->name() == name;
	});
}

void XdgSession::fail(uint32_t code, const char *why) {
	wl_resource_post_error(resource_, code, "%s", why);
}

void XdgSession::add_toplevel(wl_client *client, uint32_t id, wl_resource *toplevel,
		std::string_view name) {
	name_toplevel(client, id, toplevel, name, false);
}

void XdgSession::restore_toplevel(wl_client *client, uint32_t id, wl_resource *toplevel,
		std::string_view name) {
	name_toplevel(client, id, toplevel, name, true);
}

void XdgSession::name_toplevel(wl_client *client, uint32_t id, wl_resource *toplevel_resource,
		std::string_view name, bool restoring) {
	if (!restore::valid_text(name)) {
		fail(XDG_SESSION_V1_ERROR_INVALID_NAME, "the name is not UTF-8 text of a usable length");
		return;
	}
	wlr_xdg_toplevel *toplevel = wlr_xdg_toplevel_from_resource(toplevel_resource);
	if (restoring && toplevel != nullptr && toplevel->base->initialized) {
		fail(XDG_SESSION_V1_ERROR_ALREADY_MAPPED, "the toplevel has committed already");
		return;
	}
	if (toplevel != nullptr && owner_.named(*toplevel) != nullptr) {
		fail(XDG_SESSION_V1_ERROR_ALREADY_ADDED, "the toplevel is in a session already");
		return;
	}
	if (has_name(name)) {
		fail(XDG_SESSION_V1_ERROR_NAME_IN_USE, "another toplevel of the session has the name");
		return;
	}
	wl_resource *resource = wl_resource_create(client, &xdg_toplevel_session_v1_interface,
		wl_resource_get_version(resource_), id);
	if (resource == nullptr) {
		wl_client_post_no_memory(client);
		return;
	}
	// A name the session knows is the window asking for its state back; a name
	// it does not know is a window added.
	bool known = restoring && active_ && toplevel != nullptr
		&& owner_.server().app_session_keeper.sessions().find_toplevel(id_, name) != nullptr;
	XdgToplevelSession &named = owner_.adopt(std::make_unique<XdgToplevelSession>(
		owner_, *this, resource, toplevel, std::string{name}, known));
	if (!active_) {
		named.make_inert();
	}
}

void XdgSession::remove_toplevel(std::string_view name) {
	if (!restore::valid_text(name)) {
		fail(XDG_SESSION_V1_ERROR_INVALID_NAME, "the name is not UTF-8 text of a usable length");
		return;
	}
	auto named = std::ranges::find(toplevels_, name, &XdgToplevelSession::name);
	if (named != toplevels_.end()) {
		(*named)->make_inert();
	}
	if (active_) {
		owner_.server().app_session_keeper.forget_toplevel(id_, name);
	}
}

void XdgSession::remove() {
	if (active_) {
		owner_.server().app_session_keeper.forget(id_);
	}
	wl_resource_destroy(resource_);
}
