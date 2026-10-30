#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/fs.h"
#include "core/settings.h"
#include "restore/saved_session.h"

namespace restore {

// $XDG_STATE_HOME/wayland-canvas when $XDG_STATE_HOME is absolute, else
// ~/.local/state/wayland-canvas; empty when neither is known.
std::string state_directory();

// The files a login reads and a session writes
// (docs/intents/workspace/restore-at-login.md): session.json, the state the
// session ends with and keeps current, and saved-session.json, the session
// saved on purpose. The only owner of both; it knows no canvas, only saved
// sessions.
class SessionStore {
public:
	explicit SessionStore(std::string directory);

	// What this login brings back, decided by `choice` and by the switch the
	// last logout stored with session.json: nullopt for nothing. A switch
	// given brings session.json back when true, and when false the saved
	// session if `choice` is saved; none given, `choice` decides alone. The
	// switch is used once: it is dropped from the file here. Also learns when
	// the saved session was saved. A file that cannot be read is set aside
	// and brings nothing.
	std::optional<SavedSession> login(settings::RestoreChoice choice);

	// Writes session.json: the state of the session as it runs, left to the
	// kernel to flush. False when the state is frozen or the write failed.
	bool keep(SavedSession state);
	// The session ends: writes session.json with the switch the logout gave
	// (none for an ending that asks no question) and has it on the disk, and
	// from then on freezes the state. False when the write failed; the state
	// is frozen either way.
	bool end(SavedSession state, std::optional<bool> reopen);
	// Once frozen, keep and save change nothing: windows closing and clients
	// dying while the session ends are not what it ended with.
	bool frozen() const;
	// Freezes the state as it stands, writing nothing: the last file is kept.
	// For an ending that comes with the clients already going (a signal at a
	// system shutdown), whose snapshot would record windows already gone.
	void freeze();
	// Lifts the freeze: a shutdown that was called off, the session going on.
	// keep and save write again.
	void thaw();
	// Rewrites session.json as it stands with `reopen` as its switch (none
	// drops it) and nothing else changed: the ending of a session whose
	// restore has not yet put the canvas back, whose snapshot would lack the
	// windows the file still holds. False when no readable file is there or
	// the write failed.
	bool set_switch(std::optional<bool> reopen);

	// Writes saved-session.json, on the disk when it returns: Save now. False
	// when the state is frozen or the write failed.
	bool save(SavedSession state);
	// When the saved session was saved: nullopt when there is none.
	std::optional<int64_t> saved_at() const;

	const std::string &directory() const;

private:
	std::string path(const char *file) const;
	// The session `path` holds; nullopt when there is no such file, or when
	// it cannot be read, in which case it is set aside beside itself.
	std::optional<SavedSession> read(const std::string &path);
	bool write(const char *file, const SavedSession &state, fs::Flush flush = fs::Flush::later);

	std::string directory_;
	bool frozen_ = false;
	std::optional<int64_t> saved_at_;
};

} // namespace restore
