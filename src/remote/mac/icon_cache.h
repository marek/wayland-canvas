#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "remote/mac/app_icon.h"

// The icons a session has read from a Mac, kept between sessions (docs/intents/apps/remote-desktops.md,
// Windows one by one). Nothing here links wlroots.
namespace remote::mac {

// $XDG_CACHE_HOME/wayland-canvas-remote/<account id>/icons, with $HOME/.cache for $XDG_CACHE_HOME
// when it is unset or not an absolute path; empty when `account_id` is not a valid account id
// or $HOME is no absolute path either.
std::string icon_cache_directory(std::string_view account_id);

// One file per app in one directory, each holding the line the app-icon script printed, so a
// reader accepts exactly what parse_app_icon accepts.
class IconCache {
public:
	// Entries hold the icon at each of `sizes`; an entry of other sizes is damaged. An empty
	// `directory` keeps nothing and finds nothing.
	IconCache(std::string directory, std::vector<int> sizes);

	// The app's icon; null when there is no entry or it is damaged.
	std::optional<IconSet> find(std::string_view key) const;

	// Keeps `line` for the app, over any entry it has, making the directory when it is missing.
	// False, and no entry, when `line` is not what the script prints for these sizes or the
	// file cannot be written.
	bool store(std::string_view key, std::string_view line) const;

	// The entry's file, directly in the directory whatever `key` holds; empty when there is no
	// directory.
	std::string entry_path(std::string_view key) const;

private:
	std::string directory_;
	std::vector<int> sizes_;
};

} // namespace remote::mac
