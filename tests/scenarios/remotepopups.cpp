// End-to-end scenario for the Mac's menus and tooltips as xdg popups of their windows
// (src/remote/mac_popups.cpp): the real wayland-canvas-remote against the real compositor and the
// stand-in Mac (remote-standins/mac.py and bin/ssh), with a stand-in Secret Service and a stand-in
// notification server on private buses. Run as the test 'remotewindows-popups'.
//
// A tooltip the Mac lists at the tooltip layer opens as a popup of its app's window, where the
// Mac put it and with no grab. A click on a window, after which the Mac lists a menu, opens the
// menu as a popup under the grab of that click; a click on the menu reaches the Mac at the menu's
// pixel; a submenu hangs on the menu with a grab of its own; and when the Mac stops listing them the
// popups close, the submenu first. A popup the compositor ends, by a press on another client's
// window, is not opened again while the Mac still lists it, and is once the Mac has stopped and
// started listing it.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "remote/state_file.h"
#include "windows/popup.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr const char *password = "hunter2";
constexpr const char *address = "192.0.2.10";
constexpr const char *account = "studio";
constexpr int mac_w = 800, mac_h = 500;

// A window of the Mac's world: front to back in the order the world lists them.
struct MacWindow {
	int id;
	const char *app, *bundle;
	int pid;
	std::string title;
	int x, y, width, height;
	int layer;
	std::string color;
};

struct World {
	std::vector<MacWindow> windows;
} world;

constexpr uint32_t documents_color = 0x3366cc, notes_color = 0xcc6633, menu_color = 0xcc3377,
	submenu_color = 0x33aacc, tooltip_color = 0x999933;

constexpr int documents_id = 101, todo_id = 102;
constexpr int menu_id = 201, submenu_id = 202, again_id = 203, tooltip_id = 210;
constexpr int menu_layer = 101, tooltip_layer = 200;

// The windows the Mac opens: a menu and a submenu of Finder, the Documents window's app, and a
// tooltip of Notes, the Todo window's app. Each lies partly over its window and partly beside it; the
// submenu clears the menu.
const MacWindow menu = {menu_id, "Finder", "com.apple.finder", 400, "", 360, 120, 90, 60, menu_layer, "#cc3377"};
const MacWindow submenu = {submenu_id, "Finder", "com.apple.finder", 400, "", 455, 140, 80, 50, menu_layer, "#33aacc"};
const MacWindow menu_again = {again_id, "Finder", "com.apple.finder", 400, "", 360, 120, 90, 60, menu_layer, "#cc3377"};
const MacWindow tooltip = {tooltip_id, "Notes", "com.apple.Notes", 401, "", 470, 410, 100, 30, tooltip_layer, "#999933"};

void reset_world() {
	world = World{};
	world.windows = {
		{documents_id, "Finder", "com.apple.finder", 400, "Documents", 100, 80, 300, 200, 0, "#3366cc"},
		{todo_id, "Notes", "com.apple.Notes", 401, "Todo", 450, 250, 200, 150, 0, "#cc6633"},
		{120, "Dock", "com.apple.dock", 160, "", 200, 440, 400, 60, 20, "#808080"},
	};
}

Child secrets, notifications, mac, session, reader;
pid_t session_group = -1;
int notified_before = 0;
std::string world_path, log_path, runtime_path, run_script;

void write_world() {
	std::string windows;
	for (const MacWindow &window : world.windows) {
		windows += std::format(R"({}{{"id": {}, "app": "{}", "bundle": "{}", "pid": {}, "title": "{}", "x": {}, "y": {}, )"
			R"("width": {}, "height": {}, "layer": {}, "color": "{}"}})",
			windows.empty() ? "" : ", ", window.id, window.app, window.bundle, window.pid, window.title, window.x,
			window.y, window.width, window.height, window.layer, window.color);
	}
	const std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "screen": {{"width": {}, "height": {}, "scale": 1}}, "menubar": true, )"
		R"("windows": [{}], "ssh": {{"list-lag": 0.2}}}})",
		password, mac_w, mac_h, windows);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

MacWindow &mac_window(int id) {
	return *std::ranges::find(world.windows, id, &MacWindow::id);
}

// The Mac opens a window in front of the others, and closes one.
void open_on_mac(const MacWindow &window) {
	world.windows.insert(world.windows.begin(), window);
	write_world();
}

void close_on_mac(int id) {
	std::erase_if(world.windows, [id](const MacWindow &window) { return window.id == id; });
	write_world();
}

// ---- the session ----

// How many protocol errors the compositor has posted to a client: a popup destroyed under another
// is one, and the session's teardown cannot tell it.
int protocol_errors = 0;
// destroyed at the run's teardown: the display does not free a logger left on it
wl_protocol_logger *error_logger = nullptr;

void count_protocol_errors(void *, wl_protocol_logger_type type, const wl_protocol_logger_message *message) {
	if (type == WL_PROTOCOL_LOGGER_EVENT && std::string_view(wl_resource_get_class(message->resource)) == "wl_display"
			&& std::string_view(message->message->name) == "error") {
		protocol_errors++;
	}
}

std::optional<remote::SessionState> session_state() {
	return remote::parse_state(read_text(remote::state_path(runtime_path + "/wayland-canvas-remote", account)));
}

bool connected() {
	const std::optional<remote::SessionState> state = session_state();
	return state && state->state == remote::State::connected;
}

bool group_gone() {
	return kill(-session_group, 0) != 0 && errno == ESRCH;
}

int mac_port() {
	return std::atoi(read_text(world_path + ".port").c_str());
}

std::vector<View *> windows_of() {
	const std::string prefix = std::format("wayland-canvas-remote.{}.", account);
	std::vector<View *> found;
	for (View *view : server->views) {
		const char *app_id = view->shell_app_id();
		if (view->mapped && app_id != nullptr && std::string_view(app_id).starts_with(prefix)) {
			found.push_back(view);
		}
	}
	return found;
}

// ---- the Mac's input ----

// The Mac's pointer input, as mac.py logged it.
struct Pointer {
	int x = 0, y = 0, buttons = 0;
};

std::vector<Pointer> pointers() {
	std::vector<Pointer> inputs;
	const std::string text = read_text(log_path);
	std::string_view rest = text;
	while (!rest.empty()) {
		const std::size_t end = rest.find('\n');
		const std::string line(rest.substr(0, end));
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
		Pointer input;
		if (std::sscanf(line.c_str(), "{\"type\": \"pointer\", \"x\": %d, \"y\": %d, \"buttons\": %d}",
				&input.x, &input.y, &input.buttons) == 3) {
			inputs.push_back(input);
		}
	}
	return inputs;
}

// Whether the pointer was at (x, y), give or take a pixel, with `buttons`, after the first `from`
// pointer events.
bool pointer_was(std::size_t from, int x, int y, int buttons) {
	const std::vector<Pointer> inputs = pointers();
	for (std::size_t i = from; i < inputs.size(); i++) {
		if (std::abs(inputs[i].x - x) <= 1 && std::abs(inputs[i].y - y) <= 1 && inputs[i].buttons == buttons) {
			return true;
		}
	}
	return false;
}

// A click that reached the Mac at (x, y): its press, and the release after it, not the motion
// that came to the pixel before.
bool click_was(std::size_t from, int x, int y) {
	const std::vector<Pointer> inputs = pointers();
	for (std::size_t press = from; press < inputs.size(); press++) {
		if (std::abs(inputs[press].x - x) > 1 || std::abs(inputs[press].y - y) > 1 || inputs[press].buttons != 1) {
			continue;
		}
		return pointer_was(press + 1, x, y, 0);
	}
	return false;
}

// ---- what the popups look like ----

// A window's picture on a screenshot: its corner and size in the screen's pixels.
struct Placed {
	int x = 0, y = 0, width = 0, height = 0;
};

Placed placed(const View &view) {
	const Point origin = view.surface_origin();
	const Point at = output().canvas_to_local(origin.x, origin.y);
	const wlr_box box = view.content_box();
	const int scale = static_cast<int>(std::lround(output().wlr->scale));
	return {output().lx * scale + static_cast<int>(std::lround(at.x * scale)),
		output().ly * scale + static_cast<int>(std::lround(at.y * scale)), box.width * scale, box.height * scale};
}

// Where the screenshot should show `popup`, which the Mac put at its place in the world: the Mac's
// offset from `under`, the window it lies on, from where `view` is drawn.
Placed placed_popup(const View &view, const MacWindow &under, const MacWindow &popup) {
	const Placed at = placed(view);
	return {at.x + popup.x - under.x, at.y + popup.y - under.y, popup.width, popup.height};
}

uint32_t channel_map(uint32_t color, const std::function<int(int)> &map) {
	return (static_cast<uint32_t>(map(color >> 16 & 0xff)) << 16) | (static_cast<uint32_t>(map(color >> 8 & 0xff)) << 8)
		| static_cast<uint32_t>(map(color & 0xff));
}

uint32_t rgb(const Image &screen, int x, int y) {
	if (x < 0 || y < 0 || x >= screen.width() || y >= screen.height()) {
		return 0xdeadbeef;
	}
	return screen.pixel(x, y) & 0xffffff;
}

// The probes of a window the stand-in drew (remote-standins/README.md, The picture): the border
// at the corners, the title bar, the body either side of the stripe, and the checker's four
// squares at the stripe's top-left corner. How many of them are not what the stand-in drew.
int wrong_probes(const Image &screen, const Placed &at, uint32_t color) {
	const int border = 2, title = 20, square = 2;
	const int body_width = at.width - 2 * border, body_height = at.height - 2 * border - title;
	const int stripe_x = border + body_width / 4, stripe_y = border + title;
	const int luminance = static_cast<int>((299 * (color >> 16 & 0xff) + 587 * (color >> 8 & 0xff) + 114 * (color & 0xff)) / 1000);
	const uint32_t ink = luminance < 128 ? 0xffffff : 0x000000;
	const uint32_t shade = channel_map(color, [](int c) { return c * 3 / 5; });
	const uint32_t tint = channel_map(color, [](int c) { return c + (255 - c) * 2 / 5; });
	struct Probe {
		int x, y;
		uint32_t expected;
	};
	const Probe probes[] = {
		{0, 0, shade}, {at.width - 1, at.height - 1, shade},
		{at.width / 2, border + title / 2, tint},
		{border + body_width / 8, stripe_y + body_height / 2, color},
		{stripe_x + 8 + 10, stripe_y + body_height / 2, color},
		{stripe_x, stripe_y, ink}, {stripe_x + square, stripe_y, color},
		{stripe_x, stripe_y + square, color}, {stripe_x + square, stripe_y + square, ink},
	};
	int wrong = 0;
	for (const Probe &probe : probes) {
		wrong += rgb(screen, at.x + probe.x, at.y + probe.y) != probe.expected;
	}
	return wrong;
}

// The same for the menu bar's strip.
int wrong_menu_bar(const Image &screen, const Placed &at) {
	struct Probe {
		int x, y;
		uint32_t expected;
	};
	const Probe probes[] = {{30, 12, 0x3c3c3c}, {600, 5, 0xececec}, {600, 23, 0xb0b0b0}};
	int wrong = 0;
	for (const Probe &probe : probes) {
		wrong += rgb(screen, at.x + probe.x, at.y + probe.y) != probe.expected;
	}
	return wrong;
}

// The compositor's popup that hangs on `parent`, null when there is none.
Popup *popup_on(wlr_surface *parent) {
	for (const std::unique_ptr<Popup> &popup : server->popups) {
		if (popup->wlr->parent == parent) {
			return popup.get();
		}
	}
	return nullptr;
}

// The popup `popup` is, relative to what it hangs on, as the Mac lies relative to what that is.
bool placed_as(const Popup &popup, const MacWindow &under, const MacWindow &mac_popup) {
	const wlr_box &geometry = popup.wlr->current.geometry;
	return geometry.x == mac_popup.x - under.x && geometry.y == mac_popup.y - under.y
		&& geometry.width == mac_popup.width && geometry.height == mac_popup.height;
}

// A popup holds a grab when the compositor has made one of its seat's.
bool grabs(const Popup &popup) {
	return popup.wlr->seat != nullptr;
}

// Moves a window to `x`, `y` in the first output's viewport, whole canvas units.
void place(View &view, double x, double y) {
	const Rect shown = output().viewport();
	const Point origin = view.surface_origin();
	view.translate(static_cast<int>(std::floor(shown.x + x - origin.x)), static_cast<int>(std::floor(shown.y + y - origin.y)));
}

View *documents = nullptr, *todo = nullptr, *menu_bar = nullptr, *other = nullptr;

int windows_wrong(const Image &screen) {
	return wrong_probes(screen, placed(*documents), documents_color) + wrong_probes(screen, placed(*todo), notes_color)
		+ wrong_menu_bar(screen, placed(*menu_bar));
}

int tooltip_wrong(const Image &screen) {
	return wrong_probes(screen, placed_popup(*todo, mac_window(todo_id), tooltip), tooltip_color);
}

int menu_wrong(const Image &screen) {
	return wrong_probes(screen, placed_popup(*documents, mac_window(documents_id), menu), menu_color);
}

int submenu_wrong(const Image &screen) {
	return wrong_probes(screen, placed_popup(*documents, mac_window(documents_id), submenu), submenu_color);
}

// The wait for the screen to show what `wrong` finds nothing wrong with, and then the check that it
// does: the screenshot the wait read is the one checked.
std::optional<Result> drawn_as(std::string_view name, int (*wrong)(const Image &), std::string_view what) {
	if (auto wait = shot_until(name, [wrong](const Image &screen) { return wrong(screen) == 0; })) {
		return wait;
	}
	const std::optional<Image> screen = read_shot(name);
	check(screen.has_value() && wrong(*screen) == 0, what);
	return std::nullopt;
}

std::size_t inputs_before = 0;

// ---- the steps ----

// Where a click on the Documents window lands, in its own pixels: clear of every popup below.
constexpr int click_x = 30, click_y = 100;

Result devices() {
	attach_pointer();
	attach_keyboard();
	return after(200);
}

Result session_starts() {
	error_logger = wl_display_add_protocol_logger(server->display, count_protocol_errors, nullptr);
	write_world();
	setenv("CANVAS_CONNECT_REDIRECT", std::format("{}:5900=127.0.0.1:{}", address, mac_port()).c_str(), 1);
	session.start({run_script, account}, {.own_group = true});
	session_group = session.pid();
	return after(300);
}

Result windows_open() {
	if (auto wait = wait_for(titled("Documents") != nullptr && titled("Todo") != nullptr
			&& titled("Menu bar") != nullptr && connected() && settled(), {.budget_ms = 20000})) {
		return *wait;
	}
	documents = titled("Documents");
	todo = titled("Todo");
	menu_bar = titled("Menu bar");
	check(documents != nullptr && todo != nullptr && menu_bar != nullptr, "the Mac's windows and its menu bar are windows");
	if (documents == nullptr || todo == nullptr || menu_bar == nullptr) {
		return finish();
	}
	check(server->popups.empty(), "and no popup is open");
	place(*documents, 20, 40);
	place(*todo, 400, 200);
	place(*menu_bar, 0, 4);
	return after(300);
}

Result windows_are_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = drawn_as("windows", windows_wrong, "the windows are drawn, each with its own pixels")) {
		return *wait;
	}
	return after(100);
}

// ---- a tooltip: a popup with no grab ----

Result a_tooltip_shows_on_the_mac() {
	open_on_mac(tooltip);
	return after(300);
}

Result the_tooltip_opens_here() {
	if (auto wait = wait_for(server->popups.size() == 1 && settled())) {
		return *wait;
	}
	check(server->popups.size() == 1, "a tooltip of the Mac is a popup here");
	Popup *popup = popup_on(todo->surface());
	check(popup != nullptr, "of the window of its app");
	if (popup == nullptr) {
		return finish();
	}
	check(placed_as(*popup, mac_window(todo_id), tooltip),
		std::format("at its exact place, below the window's corner ({}, {}, {} x {})",
			popup->wlr->current.geometry.x, popup->wlr->current.geometry.y, popup->wlr->current.geometry.width,
			popup->wlr->current.geometry.height));
	check(!grabs(*popup) && !wlr_seat_pointer_has_grab(server->seat), "and with no grab");
	return after(100);
}

Result the_tooltip_is_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = drawn_as("tooltip", tooltip_wrong, "the tooltip is drawn with its own pixels where the Mac put it")) {
		return *wait;
	}
	return after(100);
}

Result the_tooltip_goes() {
	close_on_mac(tooltip_id);
	return after(300);
}

Result it_goes_here() {
	if (auto wait = wait_for(server->popups.empty())) {
		return *wait;
	}
	check(server->popups.empty(), "a tooltip the Mac stops listing closes here");
	check(session.running(), "and the session is still there");
	return after(100);
}

// ---- a menu: a popup under the grab of the click that opened it ----

Result a_click_on_a_window() {
	inputs_before = pointers().size();
	const Point at = on_screen(*documents, click_x, click_y);
	click(at.x, at.y);
	return after(300);
}

Result the_click_reaches_the_mac() {
	if (auto wait = wait_for(click_was(inputs_before, 100 + click_x, 80 + click_y))) {
		return *wait;
	}
	check(click_was(inputs_before, 100 + click_x, 80 + click_y), "a click on a window reaches the Mac at its pixel");
	open_on_mac(menu);
	return after(300);
}

Result the_menu_opens_here() {
	if (auto wait = wait_for(server->popups.size() == 1 && settled())) {
		return *wait;
	}
	check(server->popups.size() == 1, "a menu the Mac lists after the click is a popup here");
	Popup *popup = popup_on(documents->surface());
	check(popup != nullptr, "of the window of its app");
	if (popup == nullptr) {
		return finish();
	}
	check(placed_as(*popup, mac_window(documents_id), menu),
		std::format("at its exact place, over the window's edge ({}, {}, {} x {})", popup->wlr->current.geometry.x,
			popup->wlr->current.geometry.y, popup->wlr->current.geometry.width, popup->wlr->current.geometry.height));
	check(grabs(*popup) && wlr_seat_pointer_has_grab(server->seat), "under the grab of the click that opened it");
	return after(100);
}

Result the_menu_is_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = drawn_as("menu", menu_wrong, "the menu is drawn with its own pixels where the Mac put it")) {
		return *wait;
	}
	return after(100);
}

// The menu's own pixel 30, 40, where the Mac has it.
constexpr int menu_click_x = 30, menu_click_y = 40;

Result a_click_on_the_menu() {
	inputs_before = pointers().size();
	const Point at = on_screen(*documents, menu.x - 100 + menu_click_x, menu.y - 80 + menu_click_y);
	click(at.x, at.y);
	return after(300);
}

Result the_menu_gets_the_click() {
	if (auto wait = wait_for(click_was(inputs_before, menu.x + menu_click_x, menu.y + menu_click_y))) {
		return *wait;
	}
	check(click_was(inputs_before, menu.x + menu_click_x, menu.y + menu_click_y),
		"a click on the menu reaches the Mac at the menu's pixel");
	check(server->popups.size() == 1, "and the menu stays open: only the Mac closes it");
	open_on_mac(submenu);
	return after(300);
}

Result the_submenu_opens_here() {
	if (auto wait = wait_for(server->popups.size() == 2 && settled())) {
		return *wait;
	}
	check(server->popups.size() == 2, "a submenu is a second popup");
	Popup *first = popup_on(documents->surface());
	Popup *second = first != nullptr ? popup_on(first->wlr->base->surface) : nullptr;
	check(second != nullptr, "that hangs on the menu, not on the window");
	if (second == nullptr) {
		return finish();
	}
	check(placed_as(*second, menu, submenu), std::format("at its exact place beside the menu ({}, {}, {} x {})",
		second->wlr->current.geometry.x, second->wlr->current.geometry.y, second->wlr->current.geometry.width,
		second->wlr->current.geometry.height));
	check(grabs(*first) && grabs(*second), "both hold the grab, the submenu under the click on the menu");
	check(session.running(), "and the compositor took the chain");
	return after(100);
}

Result the_submenu_is_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = drawn_as("submenu", [](const Image &screen) { return submenu_wrong(screen) + menu_wrong(screen); },
			"the submenu is drawn beside the menu, which is as it was")) {
		return *wait;
	}
	return after(100);
}

constexpr int submenu_click_x = 30, submenu_click_y = 25;

Result a_click_on_the_submenu() {
	inputs_before = pointers().size();
	const Point at = on_screen(*documents, submenu.x - 100 + submenu_click_x, submenu.y - 80 + submenu_click_y);
	click(at.x, at.y);
	return after(300);
}

// The click picks an item: the app closes its menus.
Result the_menus_close_on_the_mac() {
	if (auto wait = wait_for(click_was(inputs_before, submenu.x + submenu_click_x, submenu.y + submenu_click_y))) {
		return *wait;
	}
	check(click_was(inputs_before, submenu.x + submenu_click_x, submenu.y + submenu_click_y),
		"a click on the submenu reaches the Mac at its pixel");
	close_on_mac(submenu_id);
	close_on_mac(menu_id);
	return after(300);
}

Result the_popups_close_here() {
	if (auto wait = wait_for(server->popups.empty() && !wlr_seat_pointer_has_grab(server->seat))) {
		return *wait;
	}
	check(server->popups.empty(), "the menu and the submenu the Mac stops listing are gone here");
	check(!wlr_seat_pointer_has_grab(server->seat), "with their grab");
	check(session.running() && windows_of().size() == 3, "and the session is whole, with its windows");
	return after(100);
}

// ---- a popup the compositor ends ----

Result another_click_on_the_window() {
	inputs_before = pointers().size();
	const Point at = on_screen(*documents, click_x, click_y);
	click(at.x, at.y);
	return after(300);
}

Result a_menu_opens_again() {
	if (auto wait = wait_for(click_was(inputs_before, 100 + click_x, 80 + click_y))) {
		return *wait;
	}
	open_on_mac(menu_again);
	return after(300);
}

Result it_holds_a_grab() {
	if (auto wait = wait_for(server->popups.size() == 1 && settled())) {
		return *wait;
	}
	Popup *popup = popup_on(documents->surface());
	check(popup != nullptr && grabs(*popup), "a menu the Mac lists after a click is a popup under its grab");
	return after(100);
}

Result a_second_client_starts() {
	check(reader.start_client("CANVAS_REMOTE_WINDOW_CLIENT", {"--title", "reader", "--size", "160,100"}),
		"a second client started");
	return after(500);
}

// Its window stands clear of the Mac's windows, so that a press on it is a press on no window of
// the remote session.
Result its_window_opens() {
	if (auto wait = wait_for(titled("reader") != nullptr && settled())) {
		return *wait;
	}
	other = titled("reader");
	check(other != nullptr, "the second client's window mapped");
	if (other == nullptr) {
		return finish();
	}
	place(*other, 700, 300);
	check(server->popups.size() == 1, "while the menu is open");
	return after(300);
}

Result a_click_on_the_second_client() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	const Point at = on_screen(*other, 80, 50);
	click(at.x, at.y);
	return after(300);
}

Result the_compositor_ends_the_menu() {
	if (auto wait = wait_for(server->popups.empty() && !wlr_seat_pointer_has_grab(server->seat))) {
		return *wait;
	}
	check(server->popups.empty(), "a press on another client's window ends the menu's grab, and the popup is gone");
	check(session.running() && windows_of().size() == 3, "the session is whole, with its windows");
	return after(100);
}

// A window list with the menu still in it.
Result the_mac_lists_a_change() {
	mac_window(todo_id).title = "Todo (renamed)";
	write_world();
	return after(300);
}

Result the_menu_stays_closed() {
	if (auto wait = wait_for(titled("Todo (renamed)") == todo)) {
		return *wait;
	}
	check(titled("Todo (renamed)") == todo, "a window list after the end reached the session");
	return after(1000);
}

Result it_stays_closed() {
	check(server->popups.empty(), "the popup the compositor ended is not opened again while the Mac lists it");
	return after(100);
}

Result the_mac_stops_listing_it() {
	close_on_mac(again_id);
	return after(1000);
}

Result the_mac_lists_it_again() {
	check(server->popups.empty(), "a menu the Mac stopped listing stays closed");
	open_on_mac(menu_again);
	return after(300);
}

Result it_opens_again() {
	if (auto wait = wait_for(server->popups.size() == 1 && settled())) {
		return *wait;
	}
	Popup *popup = popup_on(documents->surface());
	check(popup != nullptr && placed_as(*popup, mac_window(documents_id), menu_again),
		"a menu the Mac lists again opens again, at its place");
	return after(100);
}

// The session ends with a menu and its submenu open: the popups go top down, or the compositor
// ends the session for a popup destroyed under another.
Result a_submenu_opens_again() {
	open_on_mac(submenu);
	return after(300);
}

Result the_menu_and_the_submenu_are_open() {
	if (auto wait = wait_for(server->popups.size() == 2 && settled())) {
		return *wait;
	}
	check(server->popups.size() == 2, "a menu and its submenu are open as the session ends");
	Popup *first = popup_on(documents->surface());
	check(first != nullptr && popup_on(first->wlr->base->surface) != nullptr, "the submenu hangs on the menu");
	notified_before = notifications.count("NOTIFY");
	return after(100);
}

Result disconnect() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

Result disconnected() {
	if (auto wait = wait_for(!session.running() && windows_of().empty() && server->popups.empty() && settled())) {
		return *wait;
	}
	check(group_gone(), "no process of the session is left");
	check(windows_of().empty() && server->popups.empty(), "its windows and popups closed with it");
	const std::optional<remote::SessionState> state = session_state();
	check(state && state->state == remote::State::ended && state->reason == "Disconnected",
		std::format("the session ended as asked, not as a failure ({})", state ? state->reason : "no state"));
	check(notifications.count("NOTIFY") == notified_before, "and said nothing of a failure");
	check(protocol_errors == 0, std::format("and the compositor posted no protocol error ({})", protocol_errors));
	return finish();
}

bool start_standins() {
	const char *python = std::getenv("CANVAS_STANDIN_PYTHON");
	runtime_path = tmp_root() + "/rwp";
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	if (!start_private_buses(tmp_root() + "/sb-rwp")) {
		return false;
	}
	const std::vector<std::string> keyring = {python, std::getenv("CANVAS_SECRETS_STANDIN"), "--item",
		std::format("application=wayland-canvas-remote,account={}:{}", account, password)};
	const std::string accounts = std::format(
		R"({{"version": 1, "accounts": [{{"id": "{}", "name": "Studio", "system": "macos", "address": "{}", )"
		R"("user": "marek", "windows": "one-by-one", "connection": "ssh"}}]}})", account, address);
	const std::string accounts_file = std::format("{}/wayland-canvas/plugins/canvas.remote/accounts.json",
		std::getenv("XDG_STATE_HOME"));
	mkdir_p(accounts_file.substr(0, accounts_file.rfind('/')));
	write_file(accounts_file, accounts);
	if (!secrets.start(keyring) || !secrets.prints("READY", 5000)
			|| !notifications.start({python, std::getenv("CANVAS_NOTIFICATIONS_STANDIN")})
			|| !notifications.prints("READY", 5000)) {
		std::fprintf(stderr, "remotepopups: a stand-in service did not start\n");
		return false;
	}
	world_path = scratch() + "/world.json";
	log_path = scratch() + "/input.jsonl";
	reset_world();
	write_world();
	const std::string wrapper = scratch_dir("bin");
	write_script(wrapper + "/ssh", std::format("#!/bin/sh\nexec '{}' \"$@\"\n", std::getenv("CANVAS_SSH_STANDIN")));
	put_first_on_path(wrapper);
	setenv("CANVAS_STANDIN_MAC", world_path.c_str(), 1);
	run_script = scratch() + "/run-session.sh";
	write_script(run_script, std::format("#!/bin/sh\nLD_PRELOAD='{}' exec '{}' connect \"$1\"\n",
		std::getenv("CANVAS_CONNECT_REDIRECT_SO"), std::getenv("CANVAS_REMOTE_SESSION")));
	mac.start({python, std::getenv("CANVAS_MAC_STANDIN"), "--world", world_path, "--port-file", scratch() + "/port",
		"--log", log_path});
	for (int i = 0; i < 100 && !file_exists(world_path + ".port"); i++) {
		usleep(50'000);
	}
	if (!file_exists(world_path + ".port")) {
		std::fprintf(stderr, "remotepopups: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

} // namespace

int main() {
	if (!begin("remotepopups",
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_REMOTE_WINDOW_CLIENT", "CANVAS_STANDIN_PYTHON",
				"CANVAS_MAC_STANDIN", "CANVAS_SECRETS_STANDIN", "CANVAS_NOTIFICATIONS_STANDIN", "CANVAS_SSH_STANDIN",
				"CANVAS_CONNECT_REDIRECT_SO"})) {
		return 2;
	}
	if (!start_standins()) {
		stop_private_buses();
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	std::vector<Step> steps = {
		{"devices", devices, true},
		{"the session starts", session_starts, true},
		{"the windows open", windows_open},
		{"the windows are drawn", windows_are_drawn},
		{"a tooltip shows on the Mac", a_tooltip_shows_on_the_mac},
		{"the tooltip opens here", the_tooltip_opens_here},
		{"the tooltip is drawn", the_tooltip_is_drawn},
		{"the tooltip goes", the_tooltip_goes},
		{"it goes here", it_goes_here},
		{"a click on a window", a_click_on_a_window},
		{"the click reaches the Mac", the_click_reaches_the_mac},
		{"the menu opens here", the_menu_opens_here},
		{"the menu is drawn", the_menu_is_drawn},
		{"a click on the menu", a_click_on_the_menu},
		{"the menu gets the click", the_menu_gets_the_click},
		{"the submenu opens here", the_submenu_opens_here},
		{"the submenu is drawn", the_submenu_is_drawn},
		{"a click on the submenu", a_click_on_the_submenu},
		{"the menus close on the Mac", the_menus_close_on_the_mac},
		{"the popups close here", the_popups_close_here},
		{"another click on the window", another_click_on_the_window},
		{"a menu opens again", a_menu_opens_again},
		{"it holds a grab", it_holds_a_grab},
		{"a second client starts", a_second_client_starts},
		{"its window opens", its_window_opens},
		{"a click on the second client", a_click_on_the_second_client},
		{"the compositor ends the menu", the_compositor_ends_the_menu},
		{"the Mac lists a change", the_mac_lists_a_change},
		{"the menu stays closed", the_menu_stays_closed},
		{"it stays closed", it_stays_closed},
		{"the Mac stops listing it", the_mac_stops_listing_it},
		{"the Mac lists it again", the_mac_lists_it_again},
		{"it opens again", it_opens_again},
		{"a submenu opens again", a_submenu_opens_again},
		{"the menu and the submenu are open", the_menu_and_the_submenu_are_open},
		{"disconnect", disconnect},
		{"disconnected", disconnected},
	};
	const int status = run(options, std::move(steps), [] {
		if (error_logger != nullptr) {
			wl_protocol_logger_destroy(error_logger);
			error_logger = nullptr;
		}
	});
	stop_private_buses();
	return status;
}
