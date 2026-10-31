// Unit tests for src/remote/popup_stacks.cpp: which of the Mac's menus and tooltips hang on which
// window, in the order they open. Run via `meson test` (test 'remote-popup-stacks').

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "remote/mac/classification.h"
#include "remote/mac/window_list.h"
#include "remote/popup_stacks.h"

namespace {

using unit::check;
using namespace remote;

mac::Window window(std::int64_t id, int pid, int layer, mac::Rect bounds = {10, 10, 100, 80},
	std::string app = "App") {
	mac::Window made;
	made.id = id;
	made.pid = pid;
	made.app = std::move(app);
	made.bundle = "com.example." + std::to_string(pid);
	made.bounds = bounds;
	made.layer = layer;
	return made;
}

mac::WindowList list_of(std::vector<mac::Window> windows) {
	mac::WindowList list;
	list.displays = {{1, {0, 0, 400, 300}, 2, true}};
	list.windows = std::move(windows);
	return list;
}

PopupStacks stacks_of(const mac::WindowList &list) {
	return popup_stacks(list, mac::classify(list));
}

void a_list_without_popups_has_no_stacks() {
	check(stacks_of(list_of({window(1, 400, mac::layer::normal)})).empty());
}

void a_menu_hangs_on_the_window_of_its_app() {
	const PopupStacks stacks = stacks_of(list_of({
		window(30, 400, mac::layer::popup_menu), window(1, 400, mac::layer::normal), window(2, 401, mac::layer::normal)}));
	check(stacks.size() == 1 && stacks.contains(1), "the menu is of its app's window");
	check(stacks.at(1) == std::vector<WantedPopup>{{30, true}}, "and takes a grab");
}

void a_stack_runs_back_to_front() {
	// the Mac lists front to back: the submenu, the menu, then the window
	const PopupStacks stacks = stacks_of(list_of({
		window(32, 400, mac::layer::popup_menu), window(31, 400, mac::layer::popup_menu),
		window(1, 400, mac::layer::normal)}));
	check(stacks.size() == 1, "one window has them");
	check(stacks.at(1) == std::vector<WantedPopup>{{31, true}, {32, true}}, "the menu opens first, the submenu on it");
}

void a_tooltip_never_grabs() {
	const PopupStacks stacks = stacks_of(list_of({
		window(40, 400, mac::layer::tooltip), window(31, 400, mac::layer::popup_menu),
		window(1, 400, mac::layer::normal)}));
	check(stacks.at(1) == std::vector<WantedPopup>{{31, true}, {40, false}}, "the tooltip lies on the menu and takes none");
}

void each_window_has_its_own_stack() {
	const PopupStacks stacks = stacks_of(list_of({
		window(31, 400, mac::layer::popup_menu), window(41, 401, mac::layer::tooltip),
		window(1, 400, mac::layer::normal), window(2, 401, mac::layer::normal)}));
	check(stacks.size() == 2, "two parents");
	check(stacks.at(1) == std::vector<WantedPopup>{{31, true}} && stacks.at(2) == std::vector<WantedPopup>{{41, false}},
		"each popup on the window of its own app");
}

void an_app_with_no_window_opens_its_menu_from_the_menu_bar() {
	const PopupStacks stacks = stacks_of(list_of({
		window(31, 150, mac::layer::popup_menu),
		window(20, 150, mac::layer::menu_bar, {0, 0, 400, 12}, "Window Server"),
		window(1, 400, mac::layer::normal)}));
	check(stacks.size() == 1 && stacks.contains(20), "the menu bar is its parent");
}

void a_popup_the_classification_leaves_out_is_in_no_stack() {
	const PopupStacks stacks = stacks_of(list_of({
		window(31, 160, mac::layer::popup_menu, {10, 10, 100, 80}, "Dock"), window(1, 400, mac::layer::normal)}));
	check(stacks.empty(), "a menu of the Dock is no popup");
	mac::WindowList locked = list_of({window(31, 400, mac::layer::popup_menu), window(1, 400, mac::layer::normal)});
	locked.locked = true;
	check(stacks_of(locked).empty(), "and a locked Mac has none");
}

void a_stack_ends_at_the_depth_cap() {
	// the menu at the back opens first; the Mac lists front to back
	std::vector<mac::Window> windows;
	const std::size_t listed = max_popup_depth + 20;
	for (std::size_t i = listed; i >= 1; i--) {
		windows.push_back(window(static_cast<std::int64_t>(100 + i), 400, mac::layer::popup_menu));
	}
	windows.push_back(window(1, 400, mac::layer::normal));
	const PopupStacks stacks = stacks_of(list_of(std::move(windows)));
	check(stacks.size() == 1 && stacks.at(1).size() == max_popup_depth, "the stack holds the most and no more");
	check(stacks.at(1).front().id == 101 && stacks.at(1).back().id == static_cast<std::int64_t>(100 + max_popup_depth),
		"the popups that open first are the ones kept");
}

} // namespace

int main() {
	a_list_without_popups_has_no_stacks();
	a_menu_hangs_on_the_window_of_its_app();
	a_stack_runs_back_to_front();
	a_tooltip_never_grabs();
	each_window_has_its_own_stack();
	an_app_with_no_window_opens_its_menu_from_the_menu_bar();
	a_stack_ends_at_the_depth_cap();
	a_popup_the_classification_leaves_out_is_in_no_stack();
	return unit::summary();
}
