#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "remote/mac/window_list.h"

// What the compositor is told a remote window is (docs/intents/apps/remote-desktops.md, Windows
// one by one): its app id and title, and its name in the account's session of
// xdg-session-management-v1, which a restore at login places it by (At login). Each Mac app is an
// app of its own here, so its windows group together and never with a local app of the same bundle
// id or another account's. Nothing here links wlroots.
namespace remote {

// The most bytes of a title, and of the app part of an app id and of a name, which are cut at a
// UTF-8 boundary: a Wayland message holds 4096 bytes, and the Mac's text is not bounded.
inline constexpr std::size_t max_title_bytes = 1000;
inline constexpr std::size_t max_app_bytes = 900;

struct WindowIdentity {
	std::string app_id;
	std::string title;
	std::string name;
};

// The screen as one window: `wayland-canvas-remote.<account id>`, titled with the account's name,
// named `screen`.
WindowIdentity screen_identity(std::string_view account_id, std::string_view account_name);

// A window one by one: `wayland-canvas-remote.<account id>.<bundle id>`, or `.<app name, slugged>`
// for an app with no bundle id. The slug is the name in lower case, a run of anything but ASCII
// letters and digits one dash and none at the ends, and `app` for a name with none; it holds only
// `a-z`, `0-9` and `-`, and is never empty. The title is the window's, else its app's name, else
// "Window". Its name is the app as it is in the app id, a colon and the Mac's id of the window.
// The bundle id and the slug are cut to max_app_bytes, the title to max_title_bytes.
WindowIdentity window_identity(std::string_view account_id, const mac::Window &window);

// The Mac's menu bar: `wayland-canvas-remote.<account id>.menubar`, titled "Menu bar", named
// `menubar`.
WindowIdentity menu_bar_identity(std::string_view account_id);

} // namespace remote
