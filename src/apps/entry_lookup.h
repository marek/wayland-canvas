#pragma once

#include <span>
#include <string_view>
#include "apps/apps.h"
#include "apps/desktop_entry.h"

// The desktop entry an app id names (docs/intents/apps/desktop-entries.md): the
// one rule the window list and the restore at login share. Each step looks at
// every entry and the first step that finds one answers: the id (the file name
// without ".desktop") is the app id, then equal ignoring case; StartupWMClass
// is the app id, then equal ignoring case; the id's last dot-separated part
// equals the app id ignoring case. Several at one step: the one whose id sorts
// first. Null for no match, and for an empty app id.
const App *find_entry(std::span<const App> entries, std::string_view app_id);

// An entry's id as the window list and the shell name it: the desktop file id
// without ".desktop".
std::string_view entry_id(const App &app);

// The installed entries, kept in memory for a caller that asks on every
// change of the window list.
class EntryLookup {
public:
	// Reads the entries again when a directory they were read from changed;
	// the first call reads them. A pointer find() gave is invalid after it.
	void refresh();
	const App *find(std::string_view app_id) const;
	// Every entry, for a caller that applies the rule over them itself.
	std::span<const App> entries() const { return apps_.entries(); }

private:
	Apps apps_;
};
