#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/changes.h"
#include "core/util.h"
#include "restore/app_session_store.h"
#include "restore/app_sessions.h"

class Server;

// The sessions of xdg-session-management-v1 as the compositor keeps them
// (docs/intents/workspace/restore-at-login.md): in memory for the run, and in
// app-sessions.json across logins when this run owns the session files. The
// SessionKeeper starts it, ends it and freezes it with the session files, so a
// nested or headless run keeps the sessions in memory only. The windows'
// states are collected into it when a write is due and when a window goes, so
// a window that moves is not written at every motion.
class AppSessionKeeper {
public:
	explicit AppSessionKeeper(Server &server);
	AppSessionKeeper(const AppSessionKeeper &) = delete;
	AppSessionKeeper &operator=(const AppSessionKeeper &) = delete;

	// This run owns the session files: reads app-sessions.json from
	// `directory`.
	void start(const std::string &directory);

	const restore::AppSessions &sessions() const { return sessions_; }

	// What the protocol's clients do to the sessions; each marks a write.
	void use(std::string_view id);
	void remember(std::string_view id, std::string_view name, const restore::SavedWindow &window);
	void rename_toplevel(std::string_view id, std::string_view from, std::string_view to);
	void forget(std::string_view id);
	void forget_toplevel(std::string_view id, std::string_view name);

	// Windows or desktops changed (Server::changed): a write is scheduled, at
	// most once in config::session_keep_interval_ms.
	void changed(Change what);
	// The session is ending: collects the windows' states and writes them, on
	// the disk, before any window is asked to close, then freezes the file.
	void end();
	// An ending that was called off: the file is kept current again.
	void resume();
	// The session is ending with its clients already going: the file stays as
	// the last write left it.
	void freeze();

private:
	void mark();
	void schedule();
	void keep();
	// The windows' states, into the sessions.
	void collect();
	void write(fs::Flush flush = fs::Flush::later);

	Server &server_;
	restore::AppSessions sessions_;
	std::optional<restore::AppSessionStore> store_;
	EventSourcePtr timer_;
	bool scheduled_ = false;
	bool dirty_ = false;
	bool collecting_ = false;
	bool frozen_ = false;
};
