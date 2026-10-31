#include "remote/wayland/app_session.h"

namespace remote::wl {

const xdg_session_v1_listener AppSession::listener = {
	.created = [](void *data, xdg_session_v1 *, const char *id) {
		static_cast<AppSession *>(data)->events_.session_created(id);
	},
	.restored = [](void *, xdg_session_v1 *) {},
	.replaced = [](void *data, xdg_session_v1 *) {
		static_cast<AppSession *>(data)->replaced_ = true;
	},
};

const xdg_toplevel_session_v1_listener AppSession::toplevel_listener = {
	.restored = [](void *, xdg_toplevel_session_v1 *) {},
};

AppSession::AppSession(AppSessionEvents &events, bool restoring)
	: events_(events), restoring_(restoring) {
}

AppSession::~AppSession() = default;

std::unique_ptr<AppSession> AppSession::open(Display &display, std::string_view id,
		AppSessionEvents &events) {
	xdg_session_manager_v1 *manager = display.globals().sessions;
	if (manager == nullptr) {
		return nullptr;
	}
	std::unique_ptr<AppSession> session(new AppSession(events, !id.empty()));
	const std::string wanted(id);
	// a session that is asked back is the previous run's, restored; else the app's first
	session->session_.reset(xdg_session_manager_v1_get_session(manager,
		wanted.empty() ? XDG_SESSION_MANAGER_V1_REASON_LAUNCH
			: XDG_SESSION_MANAGER_V1_REASON_SESSION_RESTORE,
		wanted.empty() ? nullptr : wanted.c_str()));
	xdg_session_v1_add_listener(session->session_.get(), &listener, session.get());
	return session;
}

xdg_toplevel_session_v1 *AppSession::name(xdg_toplevel *toplevel, std::string_view name) {
	if (replaced_) {
		return nullptr;
	}
	const std::string text(name);
	xdg_toplevel_session_v1 *named = restoring_
		? xdg_session_v1_restore_toplevel(session_.get(), toplevel, text.c_str())
		: xdg_session_v1_add_toplevel(session_.get(), toplevel, text.c_str());
	xdg_toplevel_session_v1_add_listener(named, &toplevel_listener, nullptr);
	return named;
}

} // namespace remote::wl
