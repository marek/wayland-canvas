#include "restore/xdg_sessions.h"

#include <algorithm>

#include "core/handle.h"
#include "core/server.h"
#include "restore/xdg_session.h"
#include "restore/xdg_toplevel_session.h"
#include "xdg-session-management-v1-protocol.h"

namespace {

constexpr uint32_t manager_version = 1;

XdgSessions &self_of(wl_resource *resource) {
	return *static_cast<XdgSessions *>(wl_resource_get_user_data(resource));
}

void handle_destroy_request(wl_client *, wl_resource *resource) {
	wl_resource_destroy(resource);
}

void handle_get_session_request(wl_client *client, wl_resource *resource, uint32_t id,
		uint32_t reason, const char *session_id) {
	self_of(resource).get_session(client, resource, id, reason, session_id);
}

const struct xdg_session_manager_v1_interface implementation = {
	.destroy = handle_destroy_request,
	.get_session = handle_get_session_request,
};

void handle_bind(wl_client *client, void *data, uint32_t version, uint32_t id) {
	wl_resource *resource = wl_resource_create(client, &xdg_session_manager_v1_interface,
		static_cast<int>(version), id);
	if (resource == nullptr) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, &implementation, data, nullptr);
}

} // namespace

XdgSessions::XdgSessions(Server &server) : server_(server) {}

XdgSessions::~XdgSessions() = default;

bool XdgSessions::init() {
	global_ = wl_global_create(server_.display, &xdg_session_manager_v1_interface,
		manager_version, this, handle_bind);
	if (global_ == nullptr) {
		wlr_log(WLR_ERROR, "could not create the xdg_session_manager_v1 global");
		return false;
	}
	return true;
}

void XdgSessions::finish() {
	if (global_ != nullptr) {
		wl_global_destroy(global_);
		global_ = nullptr;
	}
}

bool XdgSessions::tracking() const {
	return std::ranges::any_of(toplevels_, [](const std::unique_ptr<XdgToplevelSession> &toplevel) {
		return !toplevel->inert();
	});
}

void XdgSessions::record() {
	for (const std::unique_ptr<XdgToplevelSession> &toplevel : toplevels_) {
		toplevel->record();
	}
}

void XdgSessions::view_gone(const View &view) {
	for (const std::unique_ptr<XdgToplevelSession> &toplevel : toplevels_) {
		if (toplevel->of(view)) {
			toplevel->record();
		}
	}
}

std::optional<restore::SavedWindow> XdgSessions::first_commit(const View &view) {
	for (const std::unique_ptr<XdgToplevelSession> &toplevel : toplevels_) {
		if (toplevel->of(view)) {
			return toplevel->first_commit();
		}
	}
	return std::nullopt;
}

XdgToplevelSession &XdgSessions::adopt(std::unique_ptr<XdgToplevelSession> toplevel) {
	return *toplevels_.emplace_back(std::move(toplevel));
}

void XdgSessions::drop(XdgToplevelSession &toplevel) {
	destroy_owned(toplevels_, &toplevel);
}

void XdgSessions::drop(XdgSession &session) {
	destroy_owned(sessions_, &session);
}

XdgToplevelSession *XdgSessions::named(const wlr_xdg_toplevel &toplevel) const {
	auto found = std::ranges::find_if(toplevels_,
		[&toplevel](const std::unique_ptr<XdgToplevelSession> &candidate) {
			return !candidate->inert() && candidate->toplevel() == &toplevel;
		});
	return found != toplevels_.end() ? found->get() : nullptr;
}

void XdgSessions::get_session(wl_client *client, wl_resource *manager, uint32_t id,
		uint32_t reason, const char *session_id) {
	if (reason < XDG_SESSION_MANAGER_V1_REASON_LAUNCH
			|| reason > XDG_SESSION_MANAGER_V1_REASON_SESSION_RESTORE) {
		wl_resource_post_error(manager, XDG_SESSION_MANAGER_V1_ERROR_INVALID_REASON,
			"%u is not a reason", reason);
		return;
	}
	// An empty id names no session, as no id does.
	std::string_view wanted = session_id != nullptr ? session_id : "";
	if (!wanted.empty() && !restore::valid_text(wanted)) {
		wl_resource_post_error(manager, XDG_SESSION_MANAGER_V1_ERROR_INVALID_SESSION_ID,
			"the session id is not UTF-8 text of a usable length");
		return;
	}
	bool known = !wanted.empty()
		&& server_.app_session_keeper.sessions().find(wanted) != nullptr;
	wl_resource *resource = wl_resource_create(client, &xdg_session_v1_interface,
		wl_resource_get_version(manager), id);
	if (resource == nullptr) {
		wl_client_post_no_memory(client);
		return;
	}
	XdgSession &session = *sessions_.emplace_back(std::make_unique<XdgSession>(*this, resource,
		known ? std::string{wanted} : restore::new_session_id()));

	restore::SessionHolders::Claim claim = holders_.claim(session.id(), {client, &session});
	if (claim.in_use) {
		wl_resource_post_error(manager, XDG_SESSION_MANAGER_V1_ERROR_IN_USE,
			"the client has the session in use already");
		return;
	}
	if (claim.replaced.has_value()) {
		auto taken = std::ranges::find_if(sessions_, [&claim](const std::unique_ptr<XdgSession> &held) {
			return held.get() == claim.replaced->session;
		});
		if (taken != sessions_.end()) {
			(*taken)->replaced();
		}
	}
	server_.app_session_keeper.use(session.id());
	if (known) {
		session.send_restored();
	} else {
		session.send_created();
	}
}
