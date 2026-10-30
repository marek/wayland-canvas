#pragma once

#include <string>

#include "core/fs.h"
#include "restore/app_sessions.h"

namespace restore {

// The file of the protocol's sessions
// (docs/intents/workspace/restore-at-login.md): app-sessions.json in the state
// directory, written whole and renamed into place, read with every field
// checked. Owned only by a run that owns the session files; it knows no
// Wayland, and the freeze at an ending is the keeper's.
class AppSessionStore {
public:
	explicit AppSessionStore(std::string directory);

	// What the file holds; no session when there is no file, or when it cannot
	// be read, in which case it is set aside beside itself.
	AppSessions load() const;
	// Writes the file, on the disk when it returns with Flush::now (the
	// ending's write), else left to the kernel to flush. False when the write
	// failed.
	bool save(const AppSessions &sessions, fs::Flush flush = fs::Flush::later) const;

	const std::string &directory() const { return directory_; }
	std::string path() const;

private:
	std::string directory_;
};

} // namespace restore
