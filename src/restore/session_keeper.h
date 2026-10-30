#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "core/changes.h"
#include "core/settings.h"
#include "core/util.h"
#include "restore/saved_session.h"
#include "restore/session_store.h"

class Server;

// The compositor's side of restore at login
// (docs/intents/workspace/restore-at-login.md): what a login brings back, the
// state kept current while the session runs, and the state the session ends
// with. A login owns the session files and a nested or headless run does not
// (Options::own_session_files), and without the files every call here does
// nothing.
class SessionKeeper {
public:
	explicit SessionKeeper(Server &server);
	SessionKeeper(const SessionKeeper &) = delete;
	SessionKeeper &operator=(const SessionKeeper &) = delete;

	// Takes the files when this run is a login: reads them and decides what
	// the login brings back by `choice`, the setting in force. After the
	// settings are read, before any window is asked for.
	void start(settings::RestoreChoice choice);
	// Freezes the state and releases the timer before the display goes: the
	// windows going as the server is destroyed arm none again.
	void finish();

	// What this login brings back; nullopt for nothing. Decided once, at
	// start; the call a restore makes.
	const std::optional<restore::SavedSession> &brought_back() const;

	// Whether this run owns the session files: false for a nested or headless
	// run, which neither saves nor restores.
	bool keeps() const;

	// Windows, desktops, outputs or a screen's view changed (Server::changed):
	// a write of the state is scheduled, at most once in
	// config::session_keep_interval_ms.
	void changed(Change what);

	// The session is ending: saves its state before any window is asked to
	// close, with the next login's switch when the logout gave one, and from
	// then on freezes it. While a restore is putting the canvas back the
	// snapshot would lack the windows not yet back, so none is taken: only
	// the switch is written, into the file as the login found it. A second
	// ending changes nothing. True when this call took the ending, false when
	// the state was already ending or this run keeps no files.
	bool end(std::optional<bool> reopen = std::nullopt);
	// An ending that was called off, a shutdown that did not happen: the
	// state is kept current again, the changes made since the ending included.
	void resume();
	// The session is ending with its clients already going: freezes the state
	// as the last write left it, dropping a write that was waiting, and takes
	// no new snapshot. The file written last stays the session's state.
	void freeze();

	// A restore is putting the canvas back: no write of the changes takes a
	// snapshot, and one that was waiting is dropped, until release(), so the
	// file the login came from keeps what the restore has not yet brought back.
	void hold();
	// The restore is over: the first write after it takes the restored canvas.
	void release();

	// Save now: saves the live canvas as the saved session and returns its
	// time; an error when this run owns no files, the session is ending or a
	// restore is putting the canvas back.
	std::expected<int64_t, std::string> save_now();
	// When the saved session was saved; nullopt when there is none.
	std::optional<int64_t> saved_at() const;

private:
	void keep();
	// A write of the state in config::session_keep_interval_ms, unless one is
	// waiting.
	void schedule();

	Server &server_;
	std::optional<restore::SessionStore> store_;
	std::optional<restore::SavedSession> brought_back_;
	EventSourcePtr timer_;
	bool scheduled_ = false;
	bool held_ = false;
};
