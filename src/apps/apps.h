#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <sys/types.h>
#include "apps/desktop_entry.h"

// A scanned directory and its modification time, -1 when it is absent.
struct DirStamp {
	std::string dir;
	std::int64_t stamp;
};

// Installed applications.
class Apps {
public:
	// Scans $XDG_DATA_HOME/applications then each $XDG_DATA_DIRS/applications (defaults
	// ~/.local/share, /usr/local/share:/usr/share); the first file with a given desktop id
	// wins, subdirectories map to "dir-name.desktop" ids, and entries whose TryExec binary
	// isn't on $PATH are dropped. Sorted by name, case-insensitively. Replaces the list.
	void load();
	void clear();
	// Every entry that names an app, the NoDisplay ones included: those are never listed
	// by search(), but a window can still name them.
	std::span<const App> entries() const { return entries_; }

	// True when nothing is loaded, or a directory the last load scanned has been added,
	// removed or changed in its contents since (an edit in place is not seen).
	bool stale() const;

	// Indices into entries() of the listed ones, best match first (ties alphabetical); an
	// empty query lists all.
	std::vector<std::size_t> search(std::string_view query) const;

private:
	std::vector<App> entries_;
	std::vector<DirStamp> watched_;
};

// Runs the app via spawn(); Terminal=true apps run inside $TERMINAL -e.
// Returns the launched shell's pid, or -1 (no Exec, or the spawn failed).
pid_t launch(const App &app);

// True when a TryExec names a binary that can be run: an absolute path that is
// executable, or a name found on $PATH. False for an empty one.
bool try_exec_ok(const std::string &try_exec);
