#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "apps/desktop_entry.h"

// The entries a login starts (docs/intents/apps/desktop-entries.md), by the XDG
// autostart specification: the files of $XDG_CONFIG_HOME/autostart, then of each
// $XDG_CONFIG_DIRS/autostart, the first copy of a file name winning, less the
// entries the specification leaves out at this login. Read from the files at
// each call; an entry's id is its file name.
std::vector<App> autostart_entries();

// True when a login's autostart starts the app `app_id` names: `entry`, the
// entry find_entry() names for the app id (null for none), has the id of one of
// `autostart`, or find_entry() over `autostart` names the app id.
bool autostarted(std::span<const App> autostart, std::string_view app_id, const App *entry);
