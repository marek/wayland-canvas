#include "restore/xdg_toplevel_session.h"

#include "core/server.h"
#include "restore/session_snapshot.h"
#include "restore/xdg_session.h"
#include "restore/xdg_sessions.h"
#include "windows/view.h"
#include "xdg-session-management-v1-protocol.h"

namespace {

XdgToplevelSession &self_of(wl_resource *resource) {
	return *static_cast<XdgToplevelSession *>(wl_resource_get_user_data(resource));
}

void handle_destroy_request(wl_client *, wl_resource *resource) {
	wl_resource_destroy(resource);
}

void handle_rename_request(wl_client *, wl_resource *resource, const char *name) {
	self_of(resource).rename(name);
}

const struct xdg_toplevel_session_v1_interface implementation = {
	.destroy = handle_destroy_request,
	.rename = handle_rename_request,
};

void handle_resource_destroyed(wl_resource *resource) {
	XdgToplevelSession &self = self_of(resource);
	self.owner().drop(self);
}

} // namespace

XdgToplevelSession::XdgToplevelSession(XdgSessions &owner, XdgSession &session,
		wl_resource *resource, wlr_xdg_toplevel *toplevel, std::string name, bool pending)
	: owner_(owner), session_(toplevel != nullptr ? &session : nullptr), resource_(resource),
	  toplevel_(toplevel), name_(std::move(name)), pending_(pending && toplevel != nullptr) {
	wl_resource_set_implementation(resource_, &implementation, this, handle_resource_destroyed);
	// A window already gone leaves the handle inert from the start.
	if (toplevel_ != nullptr) {
		toplevel_destroy_.connect<&XdgToplevelSession::handle_toplevel_destroy>(
			toplevel_->events.destroy, this);
		session_->adopt(*this);
	}
}

XdgToplevelSession::~XdgToplevelSession() {
	if (session_ != nullptr) {
		session_->forget(*this);
	}
}

bool XdgToplevelSession::of(const View &view) const {
	return toplevel_ != nullptr && toplevel_->base->surface == view.surface();
}

View *XdgToplevelSession::view() const {
	return toplevel_ != nullptr ? View::from_surface(toplevel_->base->surface) : nullptr;
}

std::optional<restore::SavedWindow> XdgToplevelSession::first_commit() {
	if (inert() || !pending_) {
		return std::nullopt;
	}
	pending_ = false;
	const restore::SavedToplevel *kept = owner_.server().app_session_keeper.sessions()
		.find_toplevel(session_->id(), name_);
	if (kept == nullptr) {
		return std::nullopt;
	}
	xdg_toplevel_session_v1_send_restored(resource_);
	return kept->window;
}

void XdgToplevelSession::record() const {
	const View *window = view();
	if (inert() || window == nullptr || !window->mapped) {
		return;
	}
	std::optional<restore::SavedWindow> state = restore::saved_window(owner_.server(), *window);
	if (!state.has_value()) {
		return;
	}
	// The title changes all the time and the focus is no window's own.
	state->title.clear();
	state->focused = false;
	owner_.server().app_session_keeper.remember(session_->id(), name_, *state);
}

void XdgToplevelSession::make_inert() {
	if (session_ != nullptr) {
		session_->forget(*this);
	}
	detach();
}

void XdgToplevelSession::detach() {
	session_ = nullptr;
	pending_ = false;
}

void XdgToplevelSession::rename(std::string_view name) {
	if (inert()) {
		return;
	}
	if (!restore::valid_text(name)) {
		session_->fail(XDG_SESSION_V1_ERROR_INVALID_NAME,
			"the name is not UTF-8 text of a usable length");
		return;
	}
	if (session_->has_name(name)) {
		session_->fail(XDG_SESSION_V1_ERROR_NAME_IN_USE,
			"another toplevel of the session has the name");
		return;
	}
	owner_.server().app_session_keeper.rename_toplevel(session_->id(), name_, name);
	name_ = name;
}

void XdgToplevelSession::handle_toplevel_destroy() {
	toplevel_destroy_.disconnect();
	toplevel_ = nullptr;
	make_inert();
}
