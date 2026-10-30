#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "restore/saved_session.h"

namespace restore {

// A window an app named in its session, with what the compositor kept of it.
struct SavedToplevel {
	std::string name;
	SavedWindow window;

	bool operator==(const SavedToplevel &) const = default;
};

// One session of xdg-session-management-v1: the id the compositor made for
// the app, and the windows the app has named in it, the least recently set
// first.
struct AppSession {
	std::string id;
	std::vector<SavedToplevel> toplevels;

	bool operator==(const AppSession &) const = default;
};

// The protocol's sessions, as app-sessions.json holds them across logins
// (docs/intents/workspace/restore-at-login.md): the least recently used
// session first, at most config::app_sessions_max of them, and in each at
// most config::app_session_toplevels_max names. Free of the live canvas and of
// Wayland.
class AppSessions {
public:
	AppSessions() = default;
	// `sessions`, the least recently used first, cut to the bounds.
	explicit AppSessions(std::vector<AppSession> sessions);

	const std::vector<AppSession> &all() const { return sessions_; }
	const AppSession *find(std::string_view id) const;
	const SavedToplevel *find_toplevel(std::string_view id, std::string_view name) const;

	// The session `id` is the most recently used one, made empty when it is
	// not known; the least recently used go when that is more than the bound.
	void use(std::string_view id);
	// What the session knows of the window `name`, which becomes its most
	// recently set. False when it already knew exactly that.
	bool set_toplevel(std::string_view id, std::string_view name, const SavedWindow &window);
	// The state of `from` goes by the name `to`, which loses what it held; a
	// `from` the session never recorded only clears `to`. False when nothing
	// changed.
	bool rename_toplevel(std::string_view id, std::string_view from, std::string_view to);
	// The session is forgotten; false when it was not known.
	bool remove(std::string_view id);
	// The window is forgotten by its session; false when it was not known.
	bool remove_toplevel(std::string_view id, std::string_view name);

	bool operator==(const AppSessions &) const = default;

private:
	AppSession &open(std::string_view id);
	void trim_toplevels(AppSession &session);

	std::vector<AppSession> sessions_;
};

// A session id or a window name a client may use: not empty, UTF-8, at most
// config::app_session_text_max_bytes.
bool valid_text(std::string_view text);

// An id for a new session, one that cannot be guessed.
std::string new_session_id();

std::string to_json(const AppSessions &sessions);
// The sessions `text` holds; every field is checked, and the error names the
// first one that fails and why.
std::expected<AppSessions, std::string> app_sessions_from_json(std::string_view text);

} // namespace restore
