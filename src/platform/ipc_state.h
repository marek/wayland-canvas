#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "canvas/desktop.h"
#include "core/theme.h"

class Server;
typedef struct _JsonBuilder JsonBuilder;

// One mapped window as the app bar sees it (docs/intents/shell/app-bar.md).
struct WindowRow {
	uint64_t id = 0;
	std::string app_id, title;
	std::string entry; // the desktop entry the app id names (apps/entry_lookup.h); empty for none
	// The icon the window set for itself: the PNG of its buffers, else its theme name;
	// both empty for none (windows/window_icon.h).
	std::string icon_file, icon_name;
	std::optional<DesktopId> desktop;
	bool minimized = false, focused = false;
	bool operator==(const WindowRow &) const = default;
};

// The compositor's state as the protocol reports it
// (docs/intents/platform/ipc.md): the one set of serializers the `state`
// method, the events and `settings.get` share. Each adds one member, or
// more, to the object the builder is inside.
std::string_view theme_name(ThemeMode mode);
void add_outputs_array(JsonBuilder *builder, Server &server);
void add_desktops_array(JsonBuilder *builder, Server &server);
// Reads the open windows into `rows`, in the order they opened. The rows
// already there are overwritten in place, so a list read every frame
// allocates only while it grows.
void collect_windows(Server &server, std::vector<WindowRow> &rows);
void add_windows_array(JsonBuilder *builder, const std::vector<WindowRow> &rows);
// The restore at login: `active`, and while one lasts `waiting`, the keys of
// the saved apps with a place no window has taken yet. The members of the
// state's `restore` object and of the `restore` event's params alike.
void add_restore_members(JsonBuilder *builder, Server &server);
// The settings as settings.get returns them: the file, its ignored lines,
// every action with its keys and defaults in the registry's order, the
// commands, the plugin actions, each section's settings and what each
// setting takes.
void add_settings(JsonBuilder *builder, Server &server);
