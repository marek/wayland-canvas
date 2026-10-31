// Unit tests for src/remote/mac/: the line the Mac's window-list script prints, which of its
// windows become windows here, and the scripts a session runs. Run via `meson test` (test
// 'remote-window-list').
#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "remote/mac/classification.h"
#include "remote/mac/scripts.h"
#include "remote/mac/window_list.h"

namespace {

using unit::check;
using namespace remote::mac;

struct Spec {
	int id = 0;
	int pid = 0;
	std::string app;
	std::string bundle;
	std::string title;
	Rect bounds;
	int layer = layer::normal;
	// Absent leaves the member out of the line, as most fixtures do.
	std::optional<bool> onscreen = std::nullopt;
};

std::string window_json(const Spec &spec) {
	const std::string onscreen = spec.onscreen.has_value()
		? std::format(R"(, "onscreen": {})", *spec.onscreen) : std::string();
	return std::format(R"({{"id": {}, "pid": {}, "app": "{}", "bundle": "{}", "title": "{}",
		"x": {}, "y": {}, "width": {}, "height": {}, "layer": {}{}}})", spec.id, spec.pid,
		spec.app, spec.bundle, spec.title, spec.bounds.x, spec.bounds.y, spec.bounds.width,
		spec.bounds.height, spec.layer, onscreen);
}

// A window the Mac lists after the on-screen ones: minimized, of a hidden app or on another Space.
Spec off_screen(Spec spec) {
	spec.onscreen = false;
	return spec;
}

constexpr std::string_view one_display =
	R"([{"id": 1, "x": 0, "y": 0, "width": 1680, "height": 1050, "scale": 2, "main": true}])";

std::string line_of(const std::vector<Spec> &windows, bool locked = false, std::string_view displays = one_display) {
	std::string list;
	for (const Spec &spec : windows) {
		list += (list.empty() ? "" : ", ") + window_json(spec);
	}
	return std::format(R"({{"displays": {}, "windows": [{}], "locked": {}}})", displays, list,
		locked ? "true" : "false");
}

// What the test Mac answered: 11 ordinary windows, the menu bar at 24, 23 status items at 25
// and an open menu at 101. Front to back, as the list gives them. Finder (400) owns the menu
// and the two frontmost windows.
std::vector<Spec> measured_windows() {
	std::vector<Spec> windows;
	windows.push_back({900, 400, "Finder", "com.apple.finder", "", {10, 24, 266, 285}, 101});
	for (int i = 0; i < 23; i++) {
		windows.push_back({800 + i, 500 + i, std::format("Item {}", i), "", std::format("Item-{}", i),
			{1680.0 - 30 * (i + 1), 0, 28, 24}, layer::status_item});
	}
	windows.push_back({700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar});
	windows.push_back({101, 400, "Finder", "com.apple.finder", "Documents", {40, 60, 300, 200}});
	windows.push_back({102, 400, "Finder", "com.apple.finder", "", {80, 100, 300, 200}});
	windows.push_back({103, 401, "Safari", "com.apple.Safari", "Apple", {120, 140, 900, 700}});
	windows.push_back({104, 402, "Terminal", "com.apple.Terminal", "marek - zsh", {160, 180, 600, 400}});
	windows.push_back({105, 403, "Notes", "com.apple.Notes", "Shopping", {200, 220, 500, 500}});
	windows.push_back({106, 404, "Mail", "com.apple.mail", "Inbox", {240, 260, 800, 600}});
	windows.push_back({107, 405, "Messages", "com.apple.MobileSMS", "", {280, 300, 700, 500}});
	windows.push_back({108, 406, "Calendar", "com.apple.iCal", "October", {320, 340, 900, 650}});
	windows.push_back({109, 407, "System Settings", "com.apple.systempreferences", "General",
		{360, 380, 700, 500}});
	windows.push_back({110, 408, "TextEdit", "com.apple.TextEdit", "Untitled", {400, 420, 500, 400}});
	windows.push_back({111, 409, "Preview", "com.apple.Preview", "", {440, 460, 600, 500}});
	return windows;
}

// The frozen rows of a lock screen, over the same windows.
std::vector<Spec> locked_windows() {
	std::vector<Spec> windows = measured_windows();
	windows.insert(windows.begin(), {
		{950, 17, "loginwindow", "com.apple.loginwindow", "", {0, 0, 1680, 1050}, layer::login_window},
		{951, 17, "loginwindow", "com.apple.loginwindow", "", {-14160, -14475, 30000, 30000},
			layer::login_backdrop},
		{952, 150, "Window Server", "", "", {0, 0, 1680, 1050}, layer::shield},
	});
	return windows;
}

WindowList parsed(const std::string &line) {
	const std::expected<WindowList, Refused> list = parse_window_list(line);
	check(list.has_value(), list.has_value() ? "" : list.error().reason);
	return list.value_or(WindowList{});
}

std::string refusal(const std::string &line) {
	const std::expected<WindowList, Refused> list = parse_window_list(line);
	check(!list.has_value(), std::format("refuses {}", line));
	return list.has_value() ? std::string() : list.error().reason;
}

std::vector<std::int64_t> ids_of(const WindowList &list, const std::vector<std::size_t> &indexes) {
	std::vector<std::int64_t> ids;
	for (const std::size_t index : indexes) {
		ids.push_back(list.windows[index].id);
	}
	return ids;
}

// The id of the window each popup is of, by the popup's own id.
std::int64_t parent_of(const WindowList &list, const Classification &result, std::int64_t popup) {
	for (const Popup &entry : result.popups) {
		if (list.windows[entry.window].id == popup) {
			return entry.parent;
		}
	}
	check(false, std::format("{} is a popup", popup));
	return 0;
}

Classification classified(const std::vector<Spec> &windows, bool locked = false) {
	return classify(parsed(line_of(windows, locked)));
}

void test_the_measured_line() {
	const WindowList list = parsed(line_of(measured_windows()));
	check(list.displays.size() == 1);
	check(list.windows.size() == 1 + 23 + 1 + 11);
	check(!list.locked);
	if (list.displays.size() != 1 || list.windows.size() != 36) {
		return;
	}
	const Display &display = list.displays[0];
	check(display.id == 1 && display.main && display.scale == 2);
	check(display.bounds == Rect{0, 0, 1680, 1050});
	const Window &menu = list.windows[0];
	check(menu.id == 900 && menu.pid == 400 && menu.app == "Finder" && menu.layer == 101);
	check(menu.bounds == Rect{10, 24, 266, 285});
	const Window &documents = list.windows[25];
	check(documents.id == 101 && documents.title == "Documents" && documents.layer == 0);
	check(documents.bundle == "com.apple.finder");
	check(documents.bounds == Rect{40, 60, 300, 200});
}

void test_titles_with_and_without() {
	const WindowList list = parsed(line_of(measured_windows()));
	const auto titled = std::ranges::count_if(list.windows, [](const Window &window) {
		return !window.title.empty();
	});
	// the menu bar, 23 items, and 8 of the 11 ordinary windows
	check(titled == 1 + 23 + 8, std::format("{} titled", titled));
	check(list.windows[26].title.empty() && list.windows[26].id == 102);
}

void test_text_is_kept_whole() {
	const WindowList list = parsed(line_of({
		{1, 1, "Caf\u00e9 \\\"Bar\\\"", "", "\u65e5\u672c\u8a9e \\\\ tab\\t", {0, 0, 10, 10}},
	}));
	check(list.windows.size() == 1);
	if (list.windows.size() == 1) {
		check(list.windows[0].app == "Caf\u00e9 \"Bar\"");
		check(list.windows[0].title == "\u65e5\u672c\u8a9e \\ tab\t");
	}
}

void test_displays() {
	const WindowList list = parsed(line_of({}, false,
		R"([{"id": 1, "x": 0, "y": 0, "width": 1512, "height": 982.5, "scale": 2, "main": true},
		{"id": 2, "x": -1920, "y": -98, "width": 1920, "height": 1080, "scale": 1, "main": false}])"));
	check(list.displays.size() == 2);
	if (list.displays.size() != 2) {
		return;
	}
	check(list.displays[0].bounds == Rect{0, 0, 1512, 982.5});
	check(list.displays[1].bounds == Rect{-1920, -98, 1920, 1080});
	check(list.displays[1].scale == 1 && !list.displays[1].main);
}

void test_no_display_is_a_list() {
	const WindowList list = parsed(line_of({}, false, "[]"));
	check(list.displays.empty() && list.windows.empty());
}

void test_nothing_is_half_applied() {
	// the second window is wrong; the first is not returned
	const std::string reason = refusal(
		R"({"displays": [], "windows": [)" + window_json({1, 1, "A", "", "", {0, 0, 1, 1}})
		+ R"(, {"id": 2}], "locked": false})");
	check(reason == "window 2: \"pid\" is missing", reason);
}

void test_malformed_lines() {
	check(refusal("").starts_with("the line is empty"));
	check(refusal("{").starts_with("not valid JSON"));
	check(refusal("windows").starts_with("not valid JSON"));
	check(refusal("[]") == "not a JSON object");
	check(refusal("\"x\"") == "not a JSON object");
	check(refusal("{}") == "\"displays\" is missing");
	check(refusal(R"({"displays": []})") == "\"windows\" is missing");
	check(refusal(R"({"displays": {}, "windows": []})") == "\"displays\" must be a list");
	check(refusal(R"({"displays": [], "windows": "none"})") == "\"windows\" must be a list");
	check(refusal(R"({"displays": [], "windows": []})") == "\"locked\" is missing");
	check(refusal(R"({"displays": [], "windows": [], "locked": "yes"})") == "\"locked\" must be true or false");
}

// One window with `member` replaced by `text`, refused.
std::string window_refusal(std::string_view member, std::string_view text) {
	std::string json = window_json({7, 3, "App", "b", "T", {1, 2, 3, 4}, layer::normal, true});
	const std::string key = std::format("\"{}\": ", member);
	const std::size_t at = json.find(key);
	check(at != std::string::npos, std::format("{} is a member", member));
	if (at == std::string::npos) {
		return {};
	}
	const std::size_t from = at + key.size();
	const std::size_t to = json.find_first_of(",}", json[from] == '"' ? json.find('"', from + 1) : from);
	json.replace(from, to - from, text);
	return refusal(std::format(R"({{"displays": [], "windows": [{}], "locked": false}})",
		json));
}

void test_malformed_windows() {
	check(window_refusal("id", "\"7\"") == "window 1: \"id\" must be a whole number");
	check(window_refusal("id", "7.5") == "window 1: \"id\" must be a whole number");
	check(window_refusal("id", "-1").starts_with("window 1: \"id\" must be from 0 to "));
	check(window_refusal("id", "null") == "window 1: \"id\" is missing");
	check(window_refusal("pid", "-3").starts_with("window 1: \"pid\" must be from 0 to "));
	check(window_refusal("pid", "true") == "window 1: \"pid\" must be a whole number");
	check(window_refusal("app", "5") == "window 1: \"app\" must be text");
	check(window_refusal("bundle", "[]") == "window 1: \"bundle\" must be text");
	check(window_refusal("title", "5") == "window 1: \"title\" must be text");
	check(window_refusal("title", "null") == "window 1: \"title\" is missing");
	check(window_refusal("x", "\"1\"") == "window 1: \"x\" must be a number");
	check(window_refusal("y", "{}") == "window 1: \"y\" must be a number");
	check(window_refusal("width", "-1") == "window 1: has a negative size");
	check(window_refusal("height", "-0.5") == "window 1: has a negative size");
	check(window_refusal("layer", "1.5") == "window 1: \"layer\" must be a whole number");
	check(window_refusal("layer", "2147483648").starts_with("window 1: \"layer\" must be from "));
}

void test_hostile_geometry_is_refused() {
	const std::string beyond = std::format("must be from -{} to {}", static_cast<long>(max_extent), static_cast<long>(max_extent));
	const std::vector<std::string_view> hostile = {"1e300", "-1e300", "4000000000", "-4000000000", "1000000.5", "-1000000.5"};
	for (const std::string_view member : {"x", "y", "width", "height"}) {
		for (const std::string_view value : hostile) {
			check(window_refusal(member, value) == std::format("window 1: \"{}\" {}", member, beyond),
				std::format("a window's {} of {} is refused", member, value));
		}
		check(window_refusal(member, "1e999") == std::format("window 1: \"{}\" must be a number", member),
			std::format("a window's {} past any double is not a number", member));
	}
	check(parsed(line_of({{1, 1, "A", "", "", {-1e6, 1e6, 1e6, 1e6}}})).windows.size() == 1,
		"the bounds themselves are read");
	const auto displayed = [](std::string_view x, std::string_view y, std::string_view width,
			std::string_view height, std::string_view scale) {
		return refusal(std::format(R"({{"displays": [{{"id": 1, "x": {}, "y": {}, "width": {}, "height": {},
			"scale": {}, "main": true}}], "windows": [], "locked": false}})", x, y, width, height, scale));
	};
	for (const std::string_view value : hostile) {
		check(displayed(value, "0", "10", "10", "2") == "display 1: \"x\" " + beyond, std::format("a display's x of {} is refused", value));
		check(displayed("0", value, "10", "10", "2") == "display 1: \"y\" " + beyond, std::format("a display's y of {} is refused", value));
		check(displayed("0", "0", value, "10", "2") == "display 1: \"width\" " + beyond, std::format("a display's width of {} is refused", value));
		check(displayed("0", "0", "10", value, "2") == "display 1: \"height\" " + beyond, std::format("a display's height of {} is refused", value));
	}
	const std::string dense = "display 1: \"scale\" must be from 0 to 16";
	check(displayed("0", "0", "10", "10", "17") == dense, "a display denser than 16 is refused");
	check(displayed("0", "0", "10", "10", "1e300") == dense, "so is one of 1e300");
	check(displayed("0", "0", "10", "10", "4000000000") == dense, "and one of 4e9");
	check(displayed("0", "0", "10", "10", "-4000000000") == dense, "and a negative one");
	check(displayed("0", "0", "10", "10", "0") == "display 1: \"scale\" must be above 0", "and none");
	const std::string edge = R"({"displays": [{"id": 1, "x": -1000000, "y": 1000000, "width": 1000000,
		"height": 1000000, "scale": 16, "main": true}], "windows": [], "locked": false})";
	check(parsed(edge).displays.size() == 1, "the bounds and the densest display are read");
}

void test_onscreen_may_be_left_out() {
	const Spec absent{1, 7, "A", "", "", {0, 0, 100, 100}};
	Spec shown = absent;
	shown.id = 2;
	shown.onscreen = true;
	const Spec away = off_screen({3, 7, "A", "", "", {0, 0, 100, 100}});
	check(window_json(absent).find("onscreen") == std::string::npos, "the fixture leaves it out");
	const WindowList list = parsed(line_of({absent, shown, away}));
	check(list.windows.size() == 3);
	if (list.windows.size() != 3) {
		return;
	}
	check(list.windows[0].onscreen, "left out says on screen");
	check(list.windows[1].onscreen);
	check(!list.windows[2].onscreen);
	check(Window{}.onscreen);
}

void test_a_non_boolean_onscreen_is_refused() {
	for (const std::string_view text : {"\"false\"", "\"true\"", "0", "1", "null", "[]", "{}"}) {
		check(window_refusal("onscreen", text) == "window 1: \"onscreen\" must be true or false",
			std::format("onscreen {}", text));
	}
}

void test_a_wrong_onscreen_applies_nothing() {
	// the second window's flag is wrong; the first is not returned
	const std::string good = window_json(off_screen({1, 1, "A", "", "", {0, 0, 1, 1}}));
	std::string bad = window_json({2, 1, "A", "", "", {0, 0, 1, 1}, layer::normal, true});
	bad.replace(bad.rfind("true"), 4, "\"no\"");
	const std::string reason = refusal(std::format(
		R"({{"displays": [], "windows": [{}, {}], "locked": false}})", good, bad));
	check(reason == "window 2: \"onscreen\" must be true or false", reason);
}

void test_a_window_listed_twice() {
	const std::string twice = std::format(R"({{"displays": [], "windows": [{}, {}], "locked": false}})",
		window_json({5, 1, "A", "", "", {0, 0, 1, 1}}),
		window_json({5, 2, "B", "", "", {0, 0, 1, 1}}));
	check(refusal(twice) == "window 2: id 5 is listed twice");
	check(refusal(R"({"displays": [], "windows": [3], "locked": false})")
		== "window 1: is not an object");
}

void test_malformed_displays() {
	const auto displays = [](std::string_view list) {
		return refusal(std::format(R"({{"displays": {}, "windows": [], "locked": false}})", list));
	};
	check(displays(R"([{"id": 1, "x": 0, "y": 0, "width": 10, "height": 10, "scale": 2}])")
		== "display 1: \"main\" is missing");
	check(displays(R"([{"id": 0, "x": 0, "y": 0, "width": 10, "height": 10, "scale": 2,
		"main": true}])").starts_with("display 1: \"id\" must be from 1 to "));
	check(displays(R"([{"id": 1, "x": 0, "y": 0, "width": 0, "height": 10, "scale": 2,
		"main": true}])") == "display 1: has no area");
	check(displays(R"([{"id": 1, "x": 0, "y": 0, "width": 10, "height": 10, "scale": 0,
		"main": true}])") == "display 1: \"scale\" must be above 0");
	check(displays(R"([{"id": 1, "x": 0, "y": 0, "width": 10, "height": 10, "scale": "2",
		"main": true}])") == "display 1: \"scale\" must be a number");
	check(displays(R"([5])") == "display 1: is not an object");
	const std::string_view two = R"({"id": 1, "x": 0, "y": 0, "width": 10, "height": 10,
		"scale": 1, "main": true}, {"id": 1, "x": 10, "y": 0, "width": 10, "height": 10,
		"scale": 1, "main": false})";
	check(displays(std::format("[{}]", two)) == "display 2: id 1 is listed twice");
	check(displays(R"([{"id": 1, "x": 0, "y": 0, "width": 10, "height": 10, "scale": 1,
		"main": false}])") == "0 displays are main, not one");
	check(displays(R"([{"id": 1, "x": 0, "y": 0, "width": 10, "height": 10, "scale": 1,
		"main": true}, {"id": 2, "x": 10, "y": 0, "width": 10, "height": 10, "scale": 1,
		"main": true}])") == "2 displays are main, not one");
}

void test_a_list_over_the_counts_is_refused() {
	const auto windows = [](std::size_t count) {
		std::vector<Spec> specs;
		for (std::size_t i = 0; i < count; i++) {
			specs.push_back({static_cast<int>(i + 1), 400, "A", "", "", {0, 0, 1, 1}});
		}
		return line_of(specs);
	};
	check(parsed(windows(max_windows)).windows.size() == max_windows, "the most windows are read");
	check(refusal(windows(max_windows + 1)) == std::format("{} windows: no more than {} are read",
		max_windows + 1, max_windows), "one more is refused whole");
	const auto displays = [](std::size_t count) {
		std::string list;
		for (std::size_t i = 0; i < count; i++) {
			list += std::format(R"({}{{"id": {}, "x": {}, "y": 0, "width": 10, "height": 10, "scale": 1,
				"main": {}}})", i == 0 ? "" : ", ", i + 1, i * 10, i == 0 ? "true" : "false");
		}
		return line_of({}, false, "[" + list + "]");
	};
	check(parsed(displays(max_displays)).displays.size() == max_displays, "the most displays are read");
	check(refusal(displays(max_displays + 1)) == std::format("{} displays: no more than {} are read",
		max_displays + 1, max_displays), "one more is refused whole");
}

void test_ordinary_windows_are_windows() {
	const std::vector<Spec> specs = measured_windows();
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	// front to back, as listed
	check(ids_of(list, result.windows) == std::vector<std::int64_t>({101, 102, 103, 104, 105, 106,
		107, 108, 109, 110, 111}));
	check(!result.locked);
}

void test_the_dock_and_the_window_server_are_left_out() {
	std::vector<Spec> specs = measured_windows();
	specs.push_back({120, 90, "Dock", "com.apple.dock", "Dock", {0, 1000, 1680, 50}});
	specs.push_back({121, 91, "Dock", "", "", {0, 0, 10, 10}});
	specs.push_back({122, 150, "Window Server", "", "Desktop", {0, 0, 1680, 1050}});
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(result.windows.size() == 11);
	for (const std::int64_t id : ids_of(list, result.windows)) {
		check(id < 120, std::format("{} is left out", id));
	}
}

void test_a_window_without_area_is_left_out() {
	const std::vector<Spec> specs{
		{1, 7, "A", "", "", {0, 0, 0, 100}},
		{2, 7, "A", "", "", {0, 0, 100, 0}},
		{3, 7, "A", "", "", {0, 0, 100, 100}},
	};
	const WindowList list = parsed(line_of(specs));
	check(ids_of(list, classify(list).windows) == std::vector<std::int64_t>({3}));
}

void test_other_layers_are_left_out() {
	std::vector<Spec> specs;
	for (const int layer : {-2147483623, -20, 3, 8, 19, 20, 102, 500, 1000}) {
		specs.push_back({100 + static_cast<int>(specs.size()), 7, "A", "", "", {0, 0, 100, 100}, layer});
	}
	specs.push_back({1, 7, "A", "", "", {0, 0, 100, 100}});
	const WindowList list = parsed(line_of(specs));
	check(ids_of(list, classify(list).windows) == std::vector<std::int64_t>({1}));
}

void test_the_menu_bar_is_the_strip() {
	const Classification result = classified(measured_windows());
	check(result.menu_bar.has_value());
	if (!result.menu_bar.has_value()) {
		return;
	}
	check(result.menu_bar->id == 700);
	check(result.menu_bar->bounds == Rect{0, 0, 1680, 24});
	// neither the bar nor its items are windows
	check(result.windows.size() == 11);
}

void test_status_items_widen_the_strip() {
	const std::vector<Spec> specs{
		{800, 500, "Clock", "", "", {1500, 0, 200, 24}, layer::status_item},
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(result.menu_bar.has_value() && result.menu_bar->bounds == Rect{0, 0, 1700, 24});
}

void test_the_menu_bar_is_the_main_displays() {
	const std::vector<Spec> specs{
		{701, 150, "Window Server", "", "Menubar", {1680, 0, 1920, 24}, layer::menu_bar},
		{801, 500, "Clock", "", "", {3500, 0, 90, 24}, layer::status_item},
		{800, 501, "Wi-Fi", "", "", {1600, 0, 28, 24}, layer::status_item},
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
	};
	const std::string displays = R"([
		{"id": 1, "x": 0, "y": 0, "width": 1680, "height": 1050, "scale": 2, "main": true},
		{"id": 2, "x": 1680, "y": 0, "width": 1920, "height": 1080, "scale": 1, "main": false}])";
	const Classification result = classify(parsed(line_of(specs, false, displays)));
	check(result.menu_bar.has_value());
	if (result.menu_bar.has_value()) {
		check(result.menu_bar->id == 700 && result.menu_bar->bounds == Rect{0, 0, 1680, 24});
	}
}

void test_no_menu_bar_without_one_on_screen() {
	check(!classified({{1, 7, "A", "", "", {0, 0, 100, 100}}}).menu_bar.has_value());
	// status items alone make none
	check(!classified({{800, 500, "Clock", "", "", {1500, 0, 28, 24}, layer::status_item}})
		.menu_bar.has_value());
	// without a display there is no main one
	const WindowList list = parsed(line_of({
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar}}, false, "[]"));
	check(!classify(list).menu_bar.has_value());
}

void test_a_menu_is_a_popup_of_its_apps_frontmost_window() {
	const WindowList list = parsed(line_of(measured_windows()));
	const Classification result = classify(list);
	check(result.popups.size() == 1);
	// Finder has two windows here; 101 is the front one
	check(parent_of(list, result, 900) == 101);
}

void test_a_popup_goes_to_its_apps_window_not_the_frontmost_app() {
	const std::vector<Spec> specs{
		{900, 403, "Notes", "com.apple.Notes", "", {5, 5, 50, 50}, layer::popup_menu},
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
		{2, 403, "Notes", "", "N2", {0, 0, 100, 100}},
		{3, 403, "Notes", "", "N3", {0, 0, 100, 100}},
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(parent_of(list, result, 900) == 2);
}

void test_a_tooltip_is_a_popup() {
	const std::vector<Spec> specs{
		{900, 401, "Safari", "", "", {5, 5, 50, 20}, layer::tooltip},
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(result.popups.size() == 1 && parent_of(list, result, 900) == 1);
}

void test_a_popup_of_an_app_with_no_window_hangs_from_the_menu_bar() {
	const std::vector<Spec> specs{
		// a menu of a status item: its app has no window here
		{900, 500, "Wi-Fi", "", "", {1500, 24, 200, 300}, layer::popup_menu},
		{800, 500, "Wi-Fi", "", "", {1500, 0, 28, 24}, layer::status_item},
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(result.popups.size() == 1 && parent_of(list, result, 900) == 700);
}

void test_a_popup_with_nothing_to_hang_from_is_left_out() {
	const std::vector<Spec> specs{
		{900, 500, "Wi-Fi", "", "", {1500, 24, 200, 300}, layer::popup_menu},
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
	};
	check(classified(specs).popups.empty());
}

void test_a_window_that_is_not_kept_is_no_parent() {
	// the app's only window has no area: the menu hangs from the menu bar
	const std::vector<Spec> specs{
		{900, 400, "Finder", "", "", {5, 5, 50, 50}, layer::popup_menu},
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
		{1, 400, "Finder", "", "F", {0, 0, 0, 0}},
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(result.windows.empty() && result.popups.size() == 1);
	check(parent_of(list, result, 900) == 700);
}

void test_the_docks_menu_is_left_out() {
	const std::vector<Spec> specs{
		{900, 90, "Dock", "com.apple.dock", "", {5, 900, 150, 100}, layer::popup_menu},
		{901, 150, "Window Server", "", "", {5, 900, 150, 100}, layer::popup_menu},
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
	};
	check(classified(specs).popups.empty());
}

void test_popups_keep_their_order() {
	const std::vector<Spec> specs{
		{902, 401, "Safari", "", "", {5, 5, 50, 20}, layer::popup_menu},
		{901, 401, "Safari", "", "", {5, 5, 50, 20}, layer::popup_menu},
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(result.popups.size() == 2);
	if (result.popups.size() == 2) {
		check(list.windows[result.popups[0].window].id == 902);
		check(list.windows[result.popups[1].window].id == 901);
	}
}

void test_locked_is_one_screen() {
	const WindowList list = parsed(line_of(locked_windows(), true));
	check(list.locked && list.windows.size() == 39);
	const Classification result = classify(list);
	check(result.locked);
	check(result.windows.empty() && result.popups.empty() && !result.menu_bar.has_value());
}

void test_the_lock_screens_layers_are_left_out_when_not_locked() {
	// the line says unlocked, and the lock screen's windows are still none
	const WindowList list = parsed(line_of(locked_windows(), false));
	const Classification result = classify(list);
	check(!result.locked && result.windows.size() == 11);
}

void test_an_off_screen_window_is_hidden_and_none_of_the_rest() {
	std::vector<Spec> specs = measured_windows();
	specs.push_back(off_screen({201, 401, "Safari", "com.apple.Safari", "Minimized",
		{0, 0, 500, 400}}));
	specs.push_back(off_screen({202, 410, "Pages", "com.apple.iWork.Pages", "Other Space",
		{10, 10, 500, 400}}));
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	const Classification before = classified(measured_windows());
	check(ids_of(list, result.hidden) == std::vector<std::int64_t>({201, 202}));
	check(before.hidden.empty());
	check(result.windows == before.windows);
	check(result.popups.size() == 1 && before.popups.size() == 1);
	check(result.menu_bar.has_value() && before.menu_bar.has_value());
	if (result.menu_bar.has_value() && before.menu_bar.has_value()) {
		check(result.menu_bar->bounds == before.menu_bar->bounds);
		check(result.menu_bar->windows == before.menu_bar->windows);
	}
}

void test_an_off_screen_window_of_another_layer_is_left_out() {
	// a bar, a status item, a menu or a tooltip that is off screen is none of them
	const std::vector<Spec> specs{
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
		off_screen({901, 7, "Item", "", "", {1660, 0, 40, 24}, layer::status_item}),
		off_screen({902, 150, "Window Server", "", "", {1660, 0, 40, 24}, layer::menu_bar}),
		off_screen({903, 7, "A", "", "", {5, 5, 50, 20}, layer::popup_menu}),
		off_screen({904, 7, "A", "", "", {5, 5, 50, 20}, layer::tooltip}),
		off_screen({905, 17, "loginwindow", "", "", {0, 0, 1680, 1050}, layer::login_window}),
		off_screen({906, 7, "A", "", "", {0, 0, 100, 100}, 3}),
	};
	const Classification result = classified(specs);
	check(result.windows.empty() && result.hidden.empty() && result.popups.empty());
	check(result.menu_bar.has_value());
	if (result.menu_bar.has_value()) {
		check(result.menu_bar->bounds == Rect{0, 0, 1680, 24});
		check(result.menu_bar->windows.size() == 1 && result.menu_bar->windows[0] == 0);
	}
}

void test_an_off_screen_window_that_would_be_none_on_screen_is_not_hidden() {
	const std::vector<Spec> specs{
		{1, 7, "A", "", "A", {0, 0, 100, 100}},
		off_screen({120, 90, "Dock", "com.apple.dock", "Dock", {0, 1000, 1680, 50}}),
		off_screen({121, 91, "Dock", "", "", {0, 0, 10, 10}}),
		off_screen({122, 150, "Window Server", "", "Desktop", {0, 0, 1680, 1050}}),
		off_screen({123, 7, "A", "", "", {0, 0, 0, 100}}),
		off_screen({124, 7, "A", "", "", {0, 0, 100, 0}}),
		off_screen({2, 7, "A", "", "B", {0, 0, 100, 100}}),
	};
	const WindowList list = parsed(line_of(specs));
	const Classification result = classify(list);
	check(ids_of(list, result.windows) == std::vector<std::int64_t>({1}));
	check(ids_of(list, result.hidden) == std::vector<std::int64_t>({2}));
}

void test_an_off_screen_window_is_no_popup_parent() {
	// the on-screen window is the parent, though an off-screen one of its app is listed first
	const std::vector<Spec> shown{
		{900, 401, "Safari", "", "", {5, 5, 50, 20}, layer::popup_menu},
		off_screen({5, 401, "Safari", "", "Old", {0, 0, 100, 100}}),
		{1, 401, "Safari", "", "S", {0, 0, 100, 100}},
	};
	const WindowList shown_list = parsed(line_of(shown));
	const Classification with_window = classify(shown_list);
	check(with_window.popups.size() == 1 && parent_of(shown_list, with_window, 900) == 1);
	// with none of its app's windows on screen the menu hangs from the menu bar
	const std::vector<Spec> away{
		{900, 401, "Safari", "", "", {5, 5, 50, 20}, layer::popup_menu},
		{700, 150, "Window Server", "", "Menubar", {0, 0, 1680, 24}, layer::menu_bar},
		off_screen({5, 401, "Safari", "", "Old", {0, 0, 100, 100}}),
	};
	const WindowList away_list = parsed(line_of(away));
	const Classification without_window = classify(away_list);
	check(without_window.popups.size() == 1 && parent_of(away_list, without_window, 900) == 700);
	check(ids_of(away_list, without_window.hidden) == std::vector<std::int64_t>({5}));
}

void test_locked_leaves_nothing_hidden() {
	std::vector<Spec> specs = locked_windows();
	specs.push_back(off_screen({201, 401, "Safari", "com.apple.Safari", "Minimized",
		{0, 0, 500, 400}}));
	const Classification locked = classify(parsed(line_of(specs, true)));
	check(locked.locked && locked.hidden.empty() && locked.windows.empty());
	check(classify(parsed(line_of(specs, false))).hidden.size() == 1);
}

void test_layer_constants() {
	check(layer::normal == 0 && layer::menu_bar == 24 && layer::status_item == 25
		&& layer::popup_menu == 101);
	check(layer::login_window == 2000 && layer::login_backdrop == 2001
		&& layer::shield == 2147483646);
}

void test_rects() {
	const Rect a{0, 0, 10, 10};
	check(a.intersects({5, 5, 10, 10}));
	check(!a.intersects({10, 0, 10, 10}), "touching is not sharing");
	check(!a.intersects({0, 0, 0, 10}));
	check(a.united({5, -5, 10, 10}) == Rect{0, -5, 15, 15});
	check(Rect{}.empty() && !a.empty());
}

void test_scripts_carry_their_name() {
	for (const Script script : {Script::window_list, Script::raise, Script::close, Script::resize,
			Script::app_icon}) {
		const std::string source = script_source(script);
		const std::string first = std::format("{}{}\n", marker_prefix, script_name(script));
		check(source.starts_with(first), std::format("{} starts with its marker", script_name(script)));
		check(source.find(marker_prefix) == 0 && source.find(marker_prefix, 1) == std::string::npos,
			"one marker");
		check(source.find("ObjC.import('CoreGraphics')") != std::string::npos);
		check(source.find("function run(") != std::string::npos);
	}
	check(script_name(Script::window_list) == "window-list");
	check(script_name(Script::raise) == "raise");
	check(script_name(Script::close) == "close");
	check(script_name(Script::resize) == "resize");
	check(script_name(Script::app_icon) == "app-icon");
	check(marker_prefix == "// wayland-canvas-remote: ");
}

void test_scripts_use_what_was_measured() {
	const auto has = [](Script script, std::string_view text) {
		return script_source(script).find(text) != std::string::npos;
	};
	check(has(Script::window_list, "CGWindowListCopyWindowInfo"));
	check(has(Script::window_list, "kCGWindowListExcludeDesktopElements"));
	check(has(Script::window_list, "backingScaleFactor"));
	check(has(Script::window_list, "CGSessionCopyCurrentDictionary"));
	check(has(Script::window_list, "fileHandleWithStandardOutput"));
	check(has(Script::window_list, "delay("));
	check(has(Script::raise, accessibility_refusal) && has(Script::close, accessibility_refusal)
		&& has(Script::resize, accessibility_refusal), "the refusal the session recognises is the scripts'");
	check(has(Script::raise, "AXRaise") && has(Script::raise, "AXFrontmost")
		&& has(Script::raise, "activateWithOptions"));
	check(has(Script::close, "AXCloseButton") && has(Script::close, "AXPress"));
	check(has(Script::resize, "AXSize") && has(Script::resize, "AXValueCreate"));
	check(has(Script::app_icon, "NSWorkspace") && has(Script::app_icon, "NSBitmapImageRep")
		&& has(Script::app_icon, "URLForApplicationWithBundleIdentifier")
		&& has(Script::app_icon, "runningApplicationWithProcessIdentifier"));
	// each script has only its own work
	check(!has(Script::raise, "AXValueCreate") && !has(Script::close, "AXRaise")
		&& !has(Script::resize, "AXPress") && !has(Script::window_list, "AXUIElement")
		&& !has(Script::app_icon, "AXUIElement") && !has(Script::raise, "NSBitmapImageRep"));
	// the icon is drawn in memory: no file is written, and sips is not run
	check(!has(Script::app_icon, "sips") && !has(Script::app_icon, "writeToFile")
		&& !has(Script::app_icon, "NSTask") && !has(Script::app_icon, "createFileAtPath"));
}

void test_the_scripts_list_and_raise_off_screen_windows() {
	const auto has = [](Script script, std::string_view text) {
		return script_source(script).find(text) != std::string::npos;
	};
	check(has(Script::window_list, "kCGWindowListOptionAll")
		&& has(Script::window_list, "activationPolicy")
		&& has(Script::window_list, "const MIN_OFFSCREEN_POINTS = 40"));
	check(has(Script::raise, "unhide") && has(Script::raise, "AXMinimized"));
	check(!has(Script::close, "unhide") && !has(Script::resize, "unhide")
		&& !has(Script::window_list, "unhide"));
}

void test_commands() {
	const Command list = window_list_command();
	check(list.line == "osascript -l JavaScript -");
	check(list.input == script_source(Script::window_list));
	const Command raise = raise_command(400, 101);
	check(raise.line == "osascript -l JavaScript - 400 101");
	check(raise.input == script_source(Script::raise));
	const Command close = close_command(400, 4000000000);
	check(close.line == "osascript -l JavaScript - 400 4000000000");
	check(close.input == script_source(Script::close));
	const Command resize = resize_command(400, 101, 640, 480);
	check(resize.line == "osascript -l JavaScript - 400 101 640 480");
	check(resize.input == script_source(Script::resize));
	const std::array<int, 3> sizes{32, 64, 128};
	const Command icon = app_icon_by_bundle_command("com.apple.finder", sizes);
	check(icon.line == "osascript -l JavaScript - bundle 'com.apple.finder' 32 64 128");
	check(icon.input == script_source(Script::app_icon));
	check(app_icon_by_pid_command(321, sizes).line == "osascript -l JavaScript - pid 321 32 64 128");
	check(app_icon_by_bundle_command("it's", sizes).line == R"(osascript -l JavaScript - bundle 'it'\''s' 32 64 128)");
}

void test_commands_through_sudo() {
	// the password is the first line of standard input, ahead of the script, and in no argument
	constexpr std::string_view sudo =
		"sudo -S -p '' launchctl asuser \"$(id -u)\" osascript -l JavaScript -";
	const std::string password = "p@ss word'\"$1";
	const auto shown = [&](const Command &command, Script script, std::string_view arguments) {
		const std::string name(script_name(script));
		check(command.line == std::format("{}{}", sudo, arguments),
			std::format("{}: {}", name, command.line));
		check(command.line.find(password) == std::string::npos, name + " keeps the password out");
		check(command.input == std::format("{}\n{}", password, script_source(script)),
			name + " input");
		const std::string text = command.input.substr(password.size() + 1);
		check(text.starts_with(std::format("{}{}\n", marker_prefix, name)), name + " marker first");
	};
	shown(window_list_command(password), Script::window_list, "");
	shown(raise_command(400, 101, password), Script::raise, " 400 101");
	shown(close_command(400, 4000000000, password), Script::close, " 400 4000000000");
	shown(resize_command(400, 101, 640, 480, password), Script::resize, " 400 101 640 480");
}

void test_an_empty_password_runs_the_script_in_the_ssh_session() {
	const std::vector<Command> commands{
		window_list_command(""),
		raise_command(400, 101, ""),
		close_command(400, 101, ""),
		resize_command(400, 101, 640, 480, ""),
	};
	const std::vector<Script> scripts{Script::window_list, Script::raise, Script::close,
		Script::resize};
	check(commands.size() == scripts.size());
	for (std::size_t i = 0; i < commands.size() && i < scripts.size(); i++) {
		check(commands[i].line.starts_with("osascript -l JavaScript -"), commands[i].line);
		check(!commands[i].line.contains("sudo"), commands[i].line);
		check(commands[i].input == script_source(scripts[i]), std::string(script_name(scripts[i])));
	}
	check(commands.size() == 4 && commands[1].line == "osascript -l JavaScript - 400 101"
		&& commands[3].line == "osascript -l JavaScript - 400 101 640 480");
	check(window_list_command("").line == window_list_command().line
		&& raise_command(400, 101, "").input == raise_command(400, 101).input);
}

void test_replies() {
	const Reply done = parse_reply(R"({"ok": true})");
	check(done.ok && done.reason.empty());
	const Reply refused = parse_reply(
		R"json({"ok": false, "reason": "AXSize was refused (-25205)"})json");
	check(!refused.ok && refused.reason == "AXSize was refused (-25205)");
	check(parse_reply(R"({"ok": false})").reason == "the Mac gave no reason");
	check(parse_reply(R"({"ok": false, "reason": ""})").reason == "the Mac gave no reason");
	check(parse_reply(R"({"ok": false, "reason": 4})").reason == "the Mac gave no reason");
	// an answer that is none is a failure
	for (const std::string_view line : {"", "{", "ok", "[]", "{}", R"({"ok": "yes"})",
			R"({"ok": 1})", R"({"reason": "x"})", R"({"ok": null})"}) {
		const Reply reply = parse_reply(line);
		check(!reply.ok && !reply.reason.empty(), std::format("'{}' is no answer", line));
	}
	check(parse_reply("").reason.starts_with("the Mac's answer is not JSON"));
	check(parse_reply("{}").reason == "the Mac's answer has no \"ok\" of true or false");
}

} // namespace

int main() {
	test_the_measured_line();
	test_titles_with_and_without();
	test_text_is_kept_whole();
	test_displays();
	test_no_display_is_a_list();
	test_nothing_is_half_applied();
	test_malformed_lines();
	test_malformed_windows();
	test_hostile_geometry_is_refused();
	test_onscreen_may_be_left_out();
	test_a_non_boolean_onscreen_is_refused();
	test_a_wrong_onscreen_applies_nothing();
	test_a_window_listed_twice();
	test_malformed_displays();
	test_a_list_over_the_counts_is_refused();
	test_ordinary_windows_are_windows();
	test_the_dock_and_the_window_server_are_left_out();
	test_a_window_without_area_is_left_out();
	test_other_layers_are_left_out();
	test_the_menu_bar_is_the_strip();
	test_status_items_widen_the_strip();
	test_the_menu_bar_is_the_main_displays();
	test_no_menu_bar_without_one_on_screen();
	test_a_menu_is_a_popup_of_its_apps_frontmost_window();
	test_a_popup_goes_to_its_apps_window_not_the_frontmost_app();
	test_a_tooltip_is_a_popup();
	test_a_popup_of_an_app_with_no_window_hangs_from_the_menu_bar();
	test_a_popup_with_nothing_to_hang_from_is_left_out();
	test_a_window_that_is_not_kept_is_no_parent();
	test_the_docks_menu_is_left_out();
	test_popups_keep_their_order();
	test_locked_is_one_screen();
	test_the_lock_screens_layers_are_left_out_when_not_locked();
	test_an_off_screen_window_is_hidden_and_none_of_the_rest();
	test_an_off_screen_window_of_another_layer_is_left_out();
	test_an_off_screen_window_that_would_be_none_on_screen_is_not_hidden();
	test_an_off_screen_window_is_no_popup_parent();
	test_locked_leaves_nothing_hidden();
	test_layer_constants();
	test_rects();
	test_scripts_carry_their_name();
	test_scripts_use_what_was_measured();
	test_the_scripts_list_and_raise_off_screen_windows();
	test_commands();
	test_commands_through_sudo();
	test_an_empty_password_runs_the_script_in_the_ssh_session();
	test_replies();
	return unit::summary();
}
