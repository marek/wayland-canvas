#include "remote/mac/classification.h"

#include <algorithm>
#include <string_view>

namespace remote::mac {

namespace {

enum class Fate { window, hidden, popup, menu_bar, status_item, left_out };

constexpr std::string_view dock_app = "Dock";
constexpr std::string_view dock_bundle = "com.apple.dock";
constexpr std::string_view window_server_app = "Window Server";

bool owned_by_system(const Window &window) {
	return window.app == dock_app || window.bundle == dock_bundle
		|| window.app == window_server_app;
}

// What a layer 0 window or a menu needs to be kept: an area, and an owner that is neither the
// Dock nor the Window Server.
bool kept(const Window &window) {
	return !owned_by_system(window) && !window.bounds.empty();
}

Fate fate_of(const Window &window) {
	// off screen, a window is no more than one that would be a window on screen
	if (!window.onscreen) {
		return window.layer == layer::normal && kept(window) ? Fate::hidden : Fate::left_out;
	}
	switch (window.layer) {
	case layer::normal:
		return kept(window) ? Fate::window : Fate::left_out;
	case layer::popup_menu:
	case layer::tooltip:
		return kept(window) ? Fate::popup : Fate::left_out;
	case layer::menu_bar:
		return Fate::menu_bar;
	case layer::status_item:
		return Fate::status_item;
	case layer::login_window:
	case layer::login_backdrop:
	case layer::shield:
	default:
		return Fate::left_out;
	}
}

const Display *main_display(const WindowList &list) {
	const auto found = std::ranges::find(list.displays, true, &Display::main);
	return found != list.displays.end() ? &*found : nullptr;
}

// The menu bar strip: the menu bar windows and status items that lie on `display`. The
// list puts a higher layer first, so the status items come before the bar they sit on.
std::optional<MenuBar> menu_bar_of(const WindowList &list, const Display &display) {
	std::optional<MenuBar> strip;
	for (std::size_t i = 0; i < list.windows.size(); i++) {
		const Window &window = list.windows[i];
		if (fate_of(window) != Fate::menu_bar || !window.bounds.intersects(display.bounds)) {
			continue;
		}
		if (!strip.has_value()) {
			// the frontmost bar names the strip
			strip = MenuBar{window.id, window.bounds, {}};
		} else {
			strip->bounds = strip->bounds.united(window.bounds);
		}
		strip->windows.push_back(i);
	}
	if (!strip.has_value()) {
		return strip;
	}
	for (std::size_t i = 0; i < list.windows.size(); i++) {
		const Window &window = list.windows[i];
		if (fate_of(window) == Fate::status_item && window.bounds.intersects(display.bounds)) {
			strip->bounds = strip->bounds.united(window.bounds);
			strip->windows.push_back(i);
		}
	}
	// the bars and the items were gathered apart
	std::ranges::sort(strip->windows);
	return strip;
}

} // namespace

Classification classify(const WindowList &list) {
	Classification result;
	if (list.locked) {
		result.locked = true;
		return result;
	}
	for (std::size_t i = 0; i < list.windows.size(); i++) {
		const Fate fate = fate_of(list.windows[i]);
		if (fate == Fate::window) {
			result.windows.push_back(i);
		} else if (fate == Fate::hidden) {
			result.hidden.push_back(i);
		}
	}
	if (const Display *display = main_display(list); display != nullptr) {
		result.menu_bar = menu_bar_of(list, *display);
	}
	for (std::size_t i = 0; i < list.windows.size(); i++) {
		if (fate_of(list.windows[i]) != Fate::popup) {
			continue;
		}
		const int pid = list.windows[i].pid;
		const auto parent = std::ranges::find_if(result.windows, [&](std::size_t window) {
			return list.windows[window].pid == pid;
		});
		if (parent != result.windows.end()) {
			result.popups.push_back({i, list.windows[*parent].id});
		} else if (result.menu_bar.has_value()) {
			result.popups.push_back({i, result.menu_bar->id});
		}
	}
	return result;
}

} // namespace remote::mac
