#include "remote/mac/classification.h"

#include <algorithm>
#include <string_view>

namespace remote::mac {

namespace {

enum class Fate { window, popup, menu_bar, status_item, left_out };

constexpr std::string_view dock_app = "Dock";
constexpr std::string_view dock_bundle = "com.apple.dock";
constexpr std::string_view window_server_app = "Window Server";

bool owned_by_system(const Window &window) {
	return window.app == dock_app || window.bundle == dock_bundle
		|| window.app == window_server_app;
}

Fate fate_of(const Window &window) {
	switch (window.layer) {
	case layer::normal:
		return owned_by_system(window) || window.bounds.empty() ? Fate::left_out : Fate::window;
	case layer::popup_menu:
	case layer::tooltip:
		return owned_by_system(window) || window.bounds.empty() ? Fate::left_out : Fate::popup;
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
	for (const Window &window : list.windows) {
		if (fate_of(window) != Fate::menu_bar || !window.bounds.intersects(display.bounds)) {
			continue;
		}
		// the frontmost bar names the strip
		strip = strip.has_value() ? MenuBar{strip->id, strip->bounds.united(window.bounds)}
			: MenuBar{window.id, window.bounds};
	}
	if (!strip.has_value()) {
		return strip;
	}
	for (const Window &window : list.windows) {
		if (fate_of(window) == Fate::status_item && window.bounds.intersects(display.bounds)) {
			strip->bounds = strip->bounds.united(window.bounds);
		}
	}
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
		if (fate_of(list.windows[i]) == Fate::window) {
			result.windows.push_back(i);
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
		const auto parent = std::ranges::find_if(result.windows, [&](std::size_t kept) {
			return list.windows[kept].pid == pid;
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
