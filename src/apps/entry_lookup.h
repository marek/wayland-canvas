#pragma once

#include <functional>
#include <span>
#include <string_view>
#include "apps/apps.h"
#include "apps/desktop_entry.h"

struct wl_event_loop;
struct wl_event_source;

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
	EntryLookup() = default;
	EntryLookup(const EntryLookup &) = delete;
	EntryLookup &operator=(const EntryLookup &) = delete;

	// The loop a reload runs on, and what is told when one has run. Before
	// refresh_later(), which needs both.
	void init(wl_event_loop *loop, std::function<void()> reloaded);
	// Drops a reload still waiting for the loop, before the display goes.
	void finish();

	// Reads the entries again now when a directory they were read from
	// changed; the first call reads them. For a caller that needs them
	// current before it goes on. A pointer find() gave is invalid after it.
	void refresh();
	// The same for a caller on a hot path: the first call reads the entries,
	// there being none to answer from; after a directory changed, they are
	// read again at the loop's next idle step and `reloaded` is called, the
	// entries find() answers from meanwhile being the old ones.
	void refresh_later();
	const App *find(std::string_view app_id) const;
	// Every entry, for a caller that applies the rule over them itself.
	std::span<const App> entries() const { return apps_.entries(); }

private:
	void load();
	// The idle step: reads the entries again unless a refresh() did, and tells.
	void reload();

	Apps apps_;
	bool loaded_ = false;
	wl_event_loop *loop_ = nullptr;
	std::function<void()> reloaded_;
	wl_event_source *idle_ = nullptr; // a reload is waiting for the loop
};
