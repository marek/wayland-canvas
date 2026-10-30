#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "apps/desktop_entry.h"
#include "apps/entry_lookup.h"
#include "windows/launches.h"

// What a restore at login did for one saved app.
enum class Relaunched {
	launched, // started on the launcher's launch path and recorded in the trace
	autostarted, // a login's autostart starts it: not started again
	no_entry, // no desktop entry names it: not started
	failed, // its entry could not be started
};

// A saved app to reopen: its app id as saved, and the token the trace answers
// for its windows.
struct RelaunchApp {
	std::string_view app_id;
	RestoreToken token;
};

// What the entries alone decide for one saved app: `entry` is the one to start
// when `outcome` is `launched`, null otherwise. The start can still fail.
struct RelaunchDecision {
	Relaunched outcome;
	const App *entry = nullptr;
};

// An app a login's autostart starts is skipped even when no entry names its
// app id in the launcher's list; otherwise the entry the app id names
// (find_entry) is started, and an app id that names none is not.
RelaunchDecision decide_relaunch(std::string_view app_id, std::span<const App> entries,
	std::span<const App> autostart);

// Reopens the saved apps, in order, and says what became of each, in the same
// order. Each decision is decide_relaunch()'s over the installed entries and
// this login's autostart entries; each start is launch(), the entry's Exec
// without file arguments and Terminal=true inside the terminal, and its pid is
// recorded in `launches` with the app's token.
std::vector<Relaunched> relaunch(std::span<const RelaunchApp> apps, EntryLookup &entries,
	Launches &launches);
