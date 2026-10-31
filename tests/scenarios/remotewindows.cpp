// End-to-end scenario for the remote session program showing a Mac's windows one by one
// (src/remote/mac_windows.cpp): the real wayland-canvas-remote against the real compositor and
// the stand-in Mac (remote-standins/mac.py and bin/ssh), with a stand-in Secret Service and a
// stand-in notification server on private buses.
//
// Run without an argument: two Mac windows are two windows here, each with its own pixels and no
// title bar of the compositor's, beside the menu bar as a window of its own and no Dock; a window
// covered on the Mac keeps what it last showed until it is in front; a window opening, closing,
// retitled and resized on the Mac does the same here; each app's icon is the file the
// compositor's window list names; a Mac that locks shows its screen as one window and its windows
// come back when it unlocks; a second output whose camera looks at them draws the same windows.
//
// Run with `scale2`, a Retina Mac on an output of scale 2: each window is drawn one to one.
//
// Run with `fallbacks`, each way the windows are out of reach shows the screen as one window and
// says why in the state file: a line the parser refuses, the script ending, and Remote Login
// refused for an account that connects directly.
#include <fcntl.h>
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
#include <fstream>
#include <functional>
#include <linux/input-event-codes.h>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include "canvas/desktop.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/control.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/hostile_line.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/mac_log.h"
#include "harness/run.h"
#include "harness/selection.h"
#include "harness/standin_arrow.h"
#include "platform/output.h"
#include "remote/state_file.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr const char *password = "hunter2";
constexpr const char *address = "192.0.2.10";
constexpr int mac_w = 800, mac_h = 500;

struct Account {
	const char *id, *name, *connection;
	bool clipboard = true;
};
constexpr Account accounts[] = {
	{"studio", "Studio", "ssh"},
	{"badline", "Bad Line Mac", "ssh"},
	{"ended", "Ended Mac", "ssh"},
	{"nodisplay", "No Display Mac", "ssh"},
	{"mismatch", "Mismatch Mac", "ssh"},
	{"direct", "Direct Mac", "direct"},
	{"private", "Private Mac", "ssh", false},
};

// A window of the Mac's world: front to back in the order the world lists them.
struct MacWindow {
	int id;
	const char *app, *bundle;
	int pid;
	std::string title;
	int x, y, width, height;
	int layer;
	std::string color, icon;
	bool resizable = true;
};

struct World {
	int scale = 1;
	bool locked = false, ssh_refuse = false;
	// What bin/ssh ends with on stderr when it fails, as JSON text: null is its own words
	std::string ssh_error_line = "null";
	// Whether the Mac's raise, close and resize are taken: Accessibility granted to the SSH side
	bool accessibility = true;
	// What pbpaste prints on the Mac
	std::string pasteboard;
	// How long after a change of the Mac the window list says it: the Mac's picture arrives first
	double list_lag = 0.4;
	std::optional<std::string> list_text;
	// The displays the Mac lists, as JSON; none is the one display its picture is, in points
	std::optional<std::string> displays;
	std::vector<MacWindow> windows;
} world;

constexpr uint32_t documents_color = 0x3366cc, notes_color = 0xcc6633, green = 0x33aa55, preview_color = 0x8844aa;
// The second window's colour on the Mac now
uint32_t todo_color = notes_color;

void reset_world() {
	world = World{};
	world.windows = {
		{101, "Finder", "com.apple.finder", 400, "Documents", 100, 80, 300, 200, 0, "#3366cc", "#22aadd"},
		{102, "Notes", "com.apple.Notes", 401, "Todo", 450, 250, 200, 150, 0, "#cc6633", "#ddaa22"},
		{120, "Dock", "com.apple.dock", 160, "", 200, 440, 400, 60, 20, "#808080", ""},
	};
}

Child secrets, notifications, mac, session;
pid_t session_group = -1;
std::string world_path, log_path, ssh_log_path, runtime_path, run_script;
std::string mac_command, python_command;
int notified_before = 0;
int output_scale = 1;

void write_world() {
	std::string windows;
	for (const MacWindow &window : world.windows) {
		windows += std::format(R"({}{{"id": {}, "app": "{}", "bundle": "{}", "pid": {}, "title": "{}", "x": {}, "y": {}, )"
			R"("width": {}, "height": {}, "layer": {}, "color": "{}", "resizable": {}{}}})",
			windows.empty() ? "" : ", ", window.id, window.app, window.bundle, window.pid, window.title, window.x,
			window.y, window.width, window.height, window.layer, window.color, window.resizable,
			window.icon.empty() ? "" : std::format(R"(, "icon": "{}")", window.icon));
	}
	std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "screen": {{"width": {}, "height": {}, "scale": {}}}, "menubar": true, {})"
		R"("windows": [{}], "locked": {}, "pasteboard": "{}", )"
		R"("ssh": {{"refuse": {}, "accessibility": {}, "window-list": {}, "list-lag": {}, "error-line": {}}}}})",
		password, mac_w * world.scale, mac_h * world.scale, world.scale,
		world.displays ? std::format(R"("displays": {}, )", *world.displays) : std::string(), windows, world.locked,
		world.pasteboard,
		world.ssh_refuse, world.accessibility, world.list_text ? std::format("\"{}\"", *world.list_text) : "null",
		world.list_lag, world.ssh_error_line);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

MacWindow &mac_window(int id) {
	return *std::ranges::find(world.windows, id, &MacWindow::id);
}

// ---- the session and its state ----

std::optional<remote::SessionState> state_of(std::string_view id) {
	return remote::parse_state(read_text(remote::state_path(runtime_path + "/wayland-canvas-remote", id)));
}

bool state_is(std::string_view id, remote::State wanted) {
	std::optional<remote::SessionState> state = state_of(id);
	return state && state->state == wanted;
}

bool group_gone() {
	return kill(-session_group, 0) != 0 && errno == ESRCH;
}

bool control_left() {
	std::string directory = runtime_path + "/wayland-canvas-remote";
	if (!std::filesystem::exists(directory)) {
		return false;
	}
	for (const auto &entry : std::filesystem::directory_iterator(directory)) {
		if (entry.path().extension() == ".ssh") {
			return true;
		}
	}
	return false;
}

int mac_port() {
	return std::atoi(read_text(world_path + ".port").c_str());
}

void start_session(const char *id) {
	notified_before = notifications.count("NOTIFY");
	setenv("CANVAS_CONNECT_REDIRECT", std::format("{}:5900=127.0.0.1:{}", address, mac_port()).c_str(), 1);
	session.start({run_script, id}, {.own_group = true});
	session_group = session.pid();
}

void check_ended(std::string_view id, std::string_view reason) {
	std::optional<remote::SessionState> state = state_of(id);
	check(state && state->state == remote::State::ended, std::format("{}: the state file says ended", id));
	check(state && state->reason == reason, std::format("{}: it says \"{}\"", id, reason));
	check(group_gone(), std::format("{}: no process of the session is left", id));
	check(!control_left(), std::format("{}: and no ssh control socket", id));
	check(notifications.count("NOTIFY") == notified_before, std::format("{}: and no notification", id));
}

// ---- what the windows look like ----

// The views a session of `id` has as windows one by one, and the one that is its screen.
std::vector<View *> windows_of(std::string_view id) {
	const std::string prefix = std::format("wayland-canvas-remote.{}.", id);
	std::vector<View *> found;
	for (View *view : server->views) {
		const char *app_id = view->shell_app_id();
		if (view->mapped && app_id != nullptr && std::string_view(app_id).starts_with(prefix)) {
			found.push_back(view);
		}
	}
	return found;
}

// The buffer scale a picture is drawn at: the highest of the window's surfaces, as the bars below
// the picture are one pixel at scale 1.
int picture_scale(View &view) {
	int scale = 0;
	wlr_surface_for_each_surface(view.surface(), [](wlr_surface *surface, int, int, void *data) {
		int &highest = *static_cast<int *>(data);
		highest = std::max(highest, surface->current.scale);
	}, &scale);
	return scale;
}

// A window's picture on a screenshot: its corner and size in the screen's pixels.
struct Placed {
	int x = 0, y = 0, width = 0, height = 0;
};

Placed placed_on(const Output &out, const View &view) {
	const Point origin = view.surface_origin();
	const Point at = out.canvas_to_local(origin.x, origin.y);
	const wlr_box box = view.content_box();
	const int scale = static_cast<int>(std::lround(out.wlr->scale));
	return {out.lx * scale + static_cast<int>(std::lround(at.x * scale)),
		out.ly * scale + static_cast<int>(std::lround(at.y * scale)), box.width * scale, box.height * scale};
}

Placed placed(const View &view) {
	return placed_on(output(), view);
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
int wrong_probes(const Image &screen, const Placed &at, int scale, uint32_t color) {
	const int border = std::max(1, 2 * scale), title = 20 * scale, square = std::max(1, 2 * scale);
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
		{stripe_x + 8 * scale + 10 * scale, stripe_y + body_height / 2, color},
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
int wrong_menu_bar(const Image &screen, const Placed &at, int scale) {
	struct Probe {
		int x, y;
		uint32_t expected;
	};
	const Probe probes[] = {
		{30 * scale, 12 * scale, 0x3c3c3c}, {600 * scale, 5 * scale, 0xececec}, {600 * scale, 24 * scale - 1, 0xb0b0b0},
	};
	int wrong = 0;
	for (const Probe &probe : probes) {
		wrong += rgb(screen, at.x + probe.x, at.y + probe.y) != probe.expected;
	}
	return wrong;
}

// Moves a window to `x`, `y` in the first output's viewport, whole canvas units.
void place(View &view, double x, double y) {
	const Rect shown = output().viewport();
	const Point origin = view.surface_origin();
	view.translate(static_cast<int>(std::floor(shown.x + x - origin.x)), static_cast<int>(std::floor(shown.y + y - origin.y)));
}

// ---- the windows run ----

View *documents = nullptr, *todo = nullptr, *menu_bar = nullptr;

// The three windows side by side in the first output's viewport, which fits at scale 2 as well.
void arrange_windows() {
	place(*documents, 20, 40);
	place(*todo, 400, 200);
	place(*menu_bar, 0, 4);
}

Result devices() {
	attach_pointer();
	attach_keyboard();
	return after(200);
}

Result session_starts() {
	write_world();
	start_session("studio");
	return after(300);
}

Result windows_open() {
	if (auto wait = wait_for(titled("Documents") != nullptr && titled("Todo") != nullptr
			&& titled("Menu bar") != nullptr && state_is("studio", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	documents = titled("Documents");
	todo = titled("Todo");
	menu_bar = titled("Menu bar");
	check(documents != nullptr && todo != nullptr, "each of the Mac's two windows is a window");
	check(menu_bar != nullptr, "and its menu bar is a window of its own");
	check(windows_of("studio").size() == 3, std::format("and nothing else is: the Dock is left out ({} windows)",
		windows_of("studio").size()));
	check(titled("Studio") == nullptr, "the screen is not a window while the windows are shown");
	if (documents == nullptr || todo == nullptr || menu_bar == nullptr) {
		return finish();
	}
	check(std::string_view(documents->shell_app_id()) == "wayland-canvas-remote.studio.com.apple.finder"
			&& std::string_view(todo->shell_app_id()) == "wayland-canvas-remote.studio.com.apple.Notes"
			&& std::string_view(menu_bar->shell_app_id()) == "wayland-canvas-remote.studio.menubar",
		"their app ids are the account's, then the app's bundle identifier");
	for (View *view : {documents, todo, menu_bar}) {
		check(!view->deco.ssd && view->frame_box().width == view->content_box().width
				&& view->frame_box().height == view->content_box().height,
			std::format("{} has no title bar or border of the compositor's", view->shell_title()));
	}
	check(documents->content_box().width == 300 && documents->content_box().height == 200,
		"a window is the size the Mac gave it");
	check(todo->content_box().width == 200 && todo->content_box().height == 150, "each its own");
	check(menu_bar->content_box().width == 800 && menu_bar->content_box().height == 24,
		"and the menu bar is its strip across the Mac's screen");
	check(picture_scale(*documents) == 1, "drawn at scale 1, the Mac's main display's");
	std::optional<remote::SessionState> state = state_of("studio");
	check(state && state->reason.empty(), "the state file says connected, with nothing to add");
	arrange_windows();
	return after(300);
}

bool windows_drawn(const Image &screen) {
	return documents != nullptr && todo != nullptr && menu_bar != nullptr
		&& wrong_probes(screen, placed(*documents), 1, documents_color) == 0
		&& wrong_probes(screen, placed(*todo), 1, notes_color) == 0
		&& wrong_menu_bar(screen, placed(*menu_bar), 1) == 0;
}

Result windows_are_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = shot_until("windows", windows_drawn)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("windows");
	check(screen.has_value(), "the screen was shot");
	if (!screen) {
		return finish();
	}
	check(wrong_probes(*screen, placed(*documents), 1, documents_color) == 0,
		"the first window shows its own colour and pattern");
	check(wrong_probes(*screen, placed(*todo), 1, notes_color) == 0, "the second shows its own");
	check(wrong_menu_bar(*screen, placed(*menu_bar), 1) == 0, "and the menu bar its strip");
	return after(100);
}

constexpr int preview_id = 103;

// The window that opens in front of the second one, over its top left corner.
MacWindow preview_window() {
	return {preview_id, "Preview", "com.apple.Preview", 402, "Photo", 420, 220, 120, 100, 0, "#8844aa", "#8844aa"};
}

// A window opens on the Mac in front of the second one, over its top left corner.
Result a_window_opens() {
	world.windows.insert(world.windows.begin(), preview_window());
	write_world();
	return after(300);
}

Result it_opens_here() {
	if (auto wait = wait_for(titled("Photo") != nullptr && settled())) {
		return *wait;
	}
	View *photo = titled("Photo");
	check(photo != nullptr, "a window that opens on the Mac opens here");
	if (photo == nullptr) {
		return finish();
	}
	check(std::string_view(photo->shell_app_id()) == "wayland-canvas-remote.studio.com.apple.Preview",
		"with its app's identity");
	check(photo->content_box().width == 120 && photo->content_box().height == 100, "at its size");
	check(windows_of("studio").size() == 4, "beside the others");
	place(*photo, 20, 260);
	return after(300);
}

Result it_is_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = shot_until("photo", [](const Image &screen) {
			View *photo = titled("Photo");
			return photo != nullptr && wrong_probes(screen, placed(*photo), 1, preview_color) == 0; })) {
		return *wait;
	}
	check(true, "and drawn, with its own pixels");
	return after(100);
}

// The Mac redraws the second window in another colour. The new window lies over its left 90
// columns and top 70 rows: what shows of it changes, and what is under the new window keeps what
// it last showed.
Result a_covered_window_changes() {
	mac_window(102).color = "#33aa55";
	write_world();
	return after(300);
}

bool covered_shown(const Image &screen) {
	const Placed at = placed(*todo);
	return rgb(screen, at.x + 150, at.y + 100) == green && rgb(screen, at.x + 30, at.y + 100) == green
		&& rgb(screen, at.x + 30, at.y + 30) == notes_color;
}

Result covered_part_keeps_its_pixels() {
	if (auto wait = shot_until("covered", covered_shown)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("covered");
	check(screen.has_value(), "the screen was shot");
	if (!screen) {
		return finish();
	}
	const Placed at = placed(*todo);
	check(rgb(*screen, at.x + 150, at.y + 100) == green && rgb(*screen, at.x + 30, at.y + 100) == green,
		"the part of the window that shows on the Mac changed colour");
	check(rgb(*screen, at.x + 30, at.y + 30) == notes_color,
		"the part the other window covers still shows the colour it last had");
	check(rgb(*screen, at.x + 85, at.y + 65) == notes_color && rgb(*screen, at.x + 95, at.y + 65) == green
			&& rgb(*screen, at.x + 85, at.y + 75) == green,
		"to the edge of the covering window");
	check(wrong_probes(*screen, placed(*documents), 1, documents_color) == 0, "and the first window is as it was");
	todo_color = green;
	return after(100);
}

Result the_window_closes() {
	world.windows.erase(world.windows.begin());
	write_world();
	return after(300);
}

Result it_closes_here() {
	if (auto wait = wait_for(titled("Photo") == nullptr && windows_of("studio").size() == 3)) {
		return *wait;
	}
	check(titled("Photo") == nullptr, "a window that closes on the Mac closes here");
	check(titled("Documents") == documents && titled("Todo") == todo, "and the others stay");
	return after(100);
}

Result a_window_is_retitled() {
	mac_window(101).title = "Documents (edited)";
	write_world();
	return after(300);
}

Result it_is_retitled_here() {
	if (auto wait = wait_for(titled("Documents (edited)") != nullptr)) {
		return *wait;
	}
	check(titled("Documents (edited)") == documents, "a window retitled on the Mac is retitled here, the same window");
	check(titled("Documents") == nullptr, "and has no other title");
	return after(100);
}

constexpr int resized_w = 340, resized_h = 220;

Result a_window_is_resized() {
	mac_window(101).width = resized_w;
	mac_window(101).height = resized_h;
	write_world();
	return after(300);
}

Result it_is_resized_here() {
	if (auto wait = wait_for(documents->content_box().width == resized_w && documents->content_box().height == resized_h
			&& settled())) {
		return *wait;
	}
	check(documents->content_box().width == resized_w && documents->content_box().height == resized_h,
		"a window resized on the Mac is resized here");
	if (auto wait = shot_until("resized", [](const Image &screen) {
			return wrong_probes(screen, placed(*documents), 1, documents_color) == 0; })) {
		return *wait;
	}
	check(true, "and drawn whole at its new size");
	check(titled("Documents (edited)") == documents, "the same window");
	return after(100);
}

// ---- icons ----

// The `icon` file the compositor's window list names for the window titled `title`.
std::string icon_file(const std::string &answer, std::string_view title) {
	JsonAnswer parsed(answer);
	JsonObject *object = parsed.object();
	if (object == nullptr || !json_object_has_member(object, "windows")) {
		return "";
	}
	JsonArray *array = json_node_get_array(json_object_get_member(object, "windows"));
	for (guint i = 0; i < json_array_get_length(array); i++) {
		JsonObject *entry = json_array_get_object_element(array, i);
		if (entry == nullptr || member_string(entry, "title") != title) {
			continue;
		}
		JsonNode *icon = json_object_has_member(entry, "icon") ? json_object_get_member(entry, "icon") : nullptr;
		if (icon != nullptr && json_node_get_node_type(icon) == JSON_NODE_OBJECT) {
			return member_string(json_node_get_object(icon), "file");
		}
	}
	return "";
}

Result icons_arrive() {
	if (auto wait = wait_for(!documents->icon.file().empty() && !todo->icon.file().empty())) {
		return *wait;
	}
	act_when(true, [] { run_msg("state", "", "list"); });
	if (auto wait = wait_for(command_done("list"))) {
		return *wait;
	}
	const std::string answer = command_out("list");
	const std::string first = icon_file(answer, "Documents"), second = icon_file(answer, "Todo");
	check(!first.empty() && !second.empty() && first != second,
		"each app's window lists an icon file of its own");
	const std::string bar = icon_file(answer, "Menu bar");
	check(bar.empty(), "and the menu bar lists none");
	std::optional<Image> one = Image::read(first), other = Image::read(second);
	check(one && (one->pixel(one->width() / 2, one->height() / 2) & 0xffffff) == 0x22aadd,
		"the first file holds the colour of its app's icon on the Mac");
	check(other && (other->pixel(other->width() / 2, other->height() / 2) & 0xffffff) == 0xddaa22,
		"the second holds its own");
	return after(100);
}

// ---- a locked Mac ----

Result the_mac_locks() {
	world.locked = true;
	write_world();
	return after(300);
}

Result its_screen_is_a_window() {
	View *screen = titled("Studio");
	if (auto wait = wait_for(screen != nullptr && screen->mode == WindowMode::fullscreen
			&& windows_of("studio").empty() && settled())) {
		return *wait;
	}
	check(screen != nullptr && screen->mode == WindowMode::fullscreen, "a locked Mac's screen is one fullscreen window");
	check(screen != nullptr && std::string_view(screen->shell_app_id()) == "wayland-canvas-remote.studio",
		"with the account's app id");
	check(windows_of("studio").empty(), "and none of its windows are open");
	std::optional<remote::SessionState> state = state_of("studio");
	check(state && state->state == remote::State::connected && state->reason.empty(),
		"the session stays connected and has no fault to report");
	return after(100);
}

Result the_mac_unlocks() {
	world.locked = false;
	write_world();
	return after(300);
}

Result its_windows_return() {
	if (auto wait = wait_for(titled("Studio") == nullptr && windows_of("studio").size() == 3 && settled())) {
		return *wait;
	}
	documents = titled("Documents (edited)");
	todo = titled("Todo");
	menu_bar = titled("Menu bar");
	check(titled("Studio") == nullptr, "an unlocked Mac's screen is not a window");
	check(documents != nullptr && todo != nullptr && menu_bar != nullptr, "its windows are back, one by one");
	if (documents == nullptr || todo == nullptr || menu_bar == nullptr) {
		return finish();
	}
	check(documents->content_box().width == resized_w && todo->content_box().width == 200, "at their sizes");
	arrange_windows();
	return after(300);
}

// ---- a second output ----

constexpr int second_w = 1280, second_h = 720;

Output *second_output() {
	return server->outputs.size() == 2 ? server->outputs.back().get() : nullptr;
}

Result a_second_output() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(add_output(second_w, second_h) != nullptr, "a second output was added");
	return after(500);
}

Result its_camera_looks_at_them() {
	if (auto wait = wait_for(server->outputs.size() == 2)) {
		return *wait;
	}
	Output *second = second_output();
	check(second != nullptr && second->lx == output().width, "it lies right of the first");
	if (second == nullptr) {
		return finish();
	}
	second->camera.jump(output().camera.current());
	return after(500);
}

bool both_outputs_draw(const Image &screen) {
	Output *second = second_output();
	if (second == nullptr || documents == nullptr || todo == nullptr || menu_bar == nullptr) {
		return false;
	}
	return wrong_probes(screen, placed_on(*second, *documents), 1, documents_color) == 0
		&& wrong_probes(screen, placed_on(*second, *todo), 1, todo_color) == 0
		&& wrong_menu_bar(screen, placed_on(*second, *menu_bar), 1) == 0
		&& wrong_probes(screen, placed(*documents), 1, documents_color) == 0;
}

Result the_same_windows_are_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = shot_until("two-outputs", both_outputs_draw)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("two-outputs");
	check(screen.has_value(), "both outputs were shot");
	if (!screen) {
		return finish();
	}
	Output *second = second_output();
	check(second != nullptr && wrong_probes(*screen, placed_on(*second, *documents), 1, documents_color) == 0
			&& wrong_probes(*screen, placed_on(*second, *todo), 1, todo_color) == 0,
		"the second output draws each window with its own pixels");
	check(second != nullptr && wrong_menu_bar(*screen, placed_on(*second, *menu_bar), 1) == 0,
		"and the menu bar");
	check(wrong_probes(*screen, placed(*documents), 1, documents_color) == 0, "beside the first, which still does");
	return after(100);
}

Result disconnect() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

// The studio's session is over, with its windows; `next` is what comes after.
Result studio_over(Result (*next)()) {
	if (auto wait = wait_for(!session.running() && windows_of("studio").empty() && titled("Studio") == nullptr
			&& settled())) {
		return *wait;
	}
	check_ended("studio", "Disconnected");
	check(windows_of("studio").empty(), "its windows closed with it");
	return next();
}

Result disconnected() {
	return studio_over(finish);
}

// ---- a Retina Mac on an output of scale 2 ----

Result output_scale_two() {
	wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_scale(&state, 2);
	wlr_output_commit_state(output().wlr, &state);
	wlr_output_state_finish(&state);
	output().camera.jump(Camera{.cx = output().lx + output().width / 2.0, .cy = output().ly + output().height / 2.0,
		.zoom = 1});
	output_scale = 2;
	check(output().wlr->scale == 2, "the output is of scale 2");
	world.scale = 2;
	return after(400);
}

Result retina_windows_open() {
	if (auto wait = wait_for(titled("Documents") != nullptr && titled("Todo") != nullptr
			&& titled("Menu bar") != nullptr && state_is("studio", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	documents = titled("Documents");
	todo = titled("Todo");
	menu_bar = titled("Menu bar");
	check(documents != nullptr && todo != nullptr && menu_bar != nullptr, "the windows open");
	if (documents == nullptr || todo == nullptr || menu_bar == nullptr) {
		return finish();
	}
	check(picture_scale(*documents) == 2 && picture_scale(*todo) == 2, "drawn at scale 2, as the Mac's main display is");
	check(documents->content_box().width == 300 && documents->content_box().height == 200,
		"each window is its size in points");
	arrange_windows();
	return after(300);
}

Result drawn_one_to_one() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	auto drawn = [](const Image &screen) {
		return documents != nullptr && wrong_probes(screen, placed(*documents), 2, documents_color) == 0
			&& wrong_probes(screen, placed(*todo), 2, notes_color) == 0
			&& wrong_menu_bar(screen, placed(*menu_bar), 2) == 0;
	};
	if (auto wait = shot_until("retina", drawn)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("retina");
	check(screen.has_value(), "the screen was shot");
	if (!screen) {
		return finish();
	}
	const Placed at = placed(*documents);
	check(at.width == 600 && at.height == 400, "a 300 x 200 pt window is 600 x 400 pixels of the screen");
	check(drawn(*screen), "each window is drawn one to one: the Mac's own pixels, at the stand-in's density");
	return after(100);
}

// ---- the fallbacks ----

struct Fallback {
	const char *id, *title, *reason;
};

constexpr Fallback badline = {"badline", "Bad Line Mac",
	"The screen is shown as one window: the window list was refused: "};
constexpr Fallback ended = {"ended", "Ended Mac",
	"The screen is shown as one window: the window list script ended: "};
constexpr Fallback direct = {"direct", "Direct Mac",
	"The screen is shown as one window: no window list and no clipboard: "
	"Remote Login refused the connection: Permission denied (publickey)"};
constexpr Fallback no_display = {"nodisplay", "No Display Mac",
	"The screen is shown as one window: the window list was refused: it lists no display"};
constexpr Fallback mismatch = {"mismatch", "Mismatch Mac",
	"The screen is shown as one window: the window list was refused: its main display of 400 x 500 points "
	"is not the screen's 800 x 500 pixels at any whole scale"};

void check_fell_back(const Fallback &fallback, bool exact) {
	View *screen = titled(fallback.title);
	check(screen != nullptr && screen->mode == WindowMode::fullscreen,
		std::format("{}: the screen is one fullscreen window", fallback.id));
	check(windows_of(fallback.id).empty(), std::format("{}: and none of the windows are open", fallback.id));
	std::optional<remote::SessionState> state = state_of(fallback.id);
	check(state && state->state == remote::State::connected, std::format("{}: the session is connected", fallback.id));
	const std::string_view said = state ? std::string_view(state->reason) : std::string_view();
	check(exact ? said == fallback.reason : said.starts_with(fallback.reason) && said.size() > std::string_view(fallback.reason).size(),
		std::format("{}: the state file says why: \"{}\"", fallback.id, said));
}

Result start_fallback(const Fallback &fallback) {
	write_world();
	start_session(fallback.id);
	return after(300);
}

Result badline_starts() {
	reset_world();
	world.list_text = "this is not a window list";
	return start_fallback(badline);
}

Result badline_falls_back() {
	if (auto wait = wait_for(titled(badline.title) != nullptr && state_is("badline", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	check_fell_back(badline, false);
	return after(100);
}

Result disconnect_badline() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

Result badline_ends() {
	if (auto wait = wait_for(!session.running() && titled(badline.title) == nullptr && settled())) {
		return *wait;
	}
	check_ended("badline", "Disconnected");
	return after(100);
}

Result ended_starts() {
	reset_world();
	world.ssh_error_line = hostile_line_json;
	return start_fallback(ended);
}

Result ended_shows_windows() {
	if (auto wait = wait_for(titled("Documents") != nullptr && state_is("ended", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	check(windows_of("ended").size() == 3, "the windows open first");
	return after(100);
}

// The window-list script is the one ssh command that stays up and says osascript: SIGTERM ends it
// on its own, with the session's other programs left running.
Result the_script_ends() {
	int ended_programs = 0;
	for (const auto &entry : std::filesystem::directory_iterator("/proc")) {
		const std::string name = entry.path().filename();
		if (name.find_first_not_of("0123456789") != std::string::npos) {
			continue;
		}
		const pid_t pid = std::atoi(name.c_str());
		if (getpgid(pid) != session_group) {
			continue;
		}
		std::ifstream file(entry.path() / "cmdline", std::ios::binary);
		std::stringstream words;
		words << file.rdbuf();
		std::string line = words.str();
		std::ranges::replace(line, '\0', ' ');
		if (line.find("osascript -l JavaScript -") != std::string::npos && line.find("app-icon") == std::string::npos
				&& kill(pid, SIGTERM) == 0) {
			ended_programs++;
		}
	}
	check(ended_programs == 1, std::format("one program ran the window list ({})", ended_programs));
	return after(300);
}

Result ended_falls_back() {
	if (auto wait = wait_for(titled(ended.title) != nullptr && windows_of("ended").empty() && settled())) {
		return *wait;
	}
	check_fell_back(ended, false);
	// what the script's ssh said last has lost its escape sequence and its invalid bytes, and the
	// sentence is cut at 1024 bytes
	std::optional<remote::SessionState> state = state_of("ended");
	constexpr std::string_view cause = "the window list script ended: ";
	check(state && state->reason == std::string(ended.reason) + hostile_words(1024 - cause.size()),
		std::format("ended: the state file carries the hostile last line cleaned and cut (\"{}\")",
			state ? state->reason.substr(0, 200) : std::string()));
	return after(100);
}

Result disconnect_ended() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

Result ended_ends() {
	if (auto wait = wait_for(!session.running() && titled(ended.title) == nullptr && settled())) {
		return *wait;
	}
	check_ended("ended", "Disconnected");
	return after(100);
}

// The Mac lists windows and no display to cut them from.
Result no_display_starts() {
	reset_world();
	world.displays = "[]";
	return start_fallback(no_display);
}

Result no_display_falls_back() {
	if (auto wait = wait_for(titled(no_display.title) != nullptr && state_is("nodisplay", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	check_fell_back(no_display, true);
	return after(100);
}

Result no_display_ends() {
	if (auto wait = wait_for(!session.running() && titled(no_display.title) == nullptr && settled())) {
		return *wait;
	}
	check_ended("nodisplay", "Disconnected");
	return after(100);
}

// The picture holds two displays side by side and the list's main display is the left one.
Result mismatch_starts() {
	reset_world();
	world.displays = std::format(
		R"([{{"id": 1, "x": 0, "y": 0, "width": {0}, "height": {1}, "scale": 1, "main": true}}, )"
		R"({{"id": 2, "x": {0}, "y": 0, "width": {0}, "height": {1}, "scale": 1, "main": false}}])", mac_w / 2, mac_h);
	return start_fallback(mismatch);
}

Result mismatch_falls_back() {
	if (auto wait = wait_for(titled(mismatch.title) != nullptr && state_is("mismatch", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	check_fell_back(mismatch, true);
	return after(100);
}

Result mismatch_ends() {
	if (auto wait = wait_for(!session.running() && titled(mismatch.title) == nullptr && settled())) {
		return *wait;
	}
	check_ended("mismatch", "Disconnected");
	return after(100);
}

Result direct_starts() {
	reset_world();
	world.ssh_refuse = true;
	return start_fallback(direct);
}

Result direct_falls_back() {
	if (auto wait = wait_for(titled(direct.title) != nullptr && state_is("direct", remote::State::connected) && settled(),
			{.budget_ms = 20000})) {
		return *wait;
	}
	check_fell_back(direct, true);
	return after(100);
}

Result disconnect_direct() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

Result direct_ends() {
	if (auto wait = wait_for(!session.running() && titled(direct.title) == nullptr && settled())) {
		return *wait;
	}
	check_ended("direct", "Disconnected");
	return finish();
}

// ---- input, closing and sizing from the canvas, the clipboard and the cursor (remotewindows-input) ----

using Events = std::vector<MacEvent>;
using Kind = MacEvent::Kind;

View *photo_view = nullptr, *other = nullptr;
// How many events the stand-in's log held when a step began: a step reads what came after.
std::size_t mark = 0;

Events mac_log() {
	return mac_events(log_path);
}

// The index of the first event after `from` that `is`, the log's length when none.
std::size_t first_after(const Events &events, std::size_t from, const std::function<bool(const MacEvent &)> &is) {
	for (std::size_t i = from; i < events.size(); i++) {
		if (is(events[i])) {
			return i;
		}
	}
	return events.size();
}

std::size_t first_of(const Events &events, std::size_t from, Kind kind) {
	return first_after(events, from, [kind](const MacEvent &event) { return event.kind == kind; });
}

// The first pointer event after `from` that holds exactly `buttons`.
std::size_t first_pointer(const Events &events, std::size_t from, int buttons) {
	return first_after(events, from,
		[buttons](const MacEvent &event) { return event.kind == Kind::pointer && event.buttons == buttons; });
}

int count_of(const Events &events, std::size_t from, Kind kind) {
	int count = 0;
	for (std::size_t i = from; i < events.size(); i++) {
		count += events[i].kind == kind;
	}
	return count;
}

struct Extent {
	int width = 0, height = 0;
	bool operator==(const Extent &) const = default;
};

Extent content_of(const View &view) {
	const wlr_box box = view.content_box();
	return {box.width, box.height};
}

// The stand-in Mac's state file (remote-standins/README.md): what its raise, close and resize changed.
bool state_closed(int window) {
	JsonAnswer state(read_text(world_path + ".state"));
	JsonObject *object = state.object();
	if (object == nullptr || !json_object_has_member(object, "closed")) {
		return false;
	}
	JsonArray *closed = json_node_get_array(json_object_get_member(object, "closed"));
	for (guint i = 0; i < json_array_get_length(closed); i++) {
		if (json_array_get_int_element(closed, i) == window) {
			return true;
		}
	}
	return false;
}

// The size the state file holds for `window`, none when it holds none.
std::optional<Extent> state_size(int window) {
	JsonAnswer state(read_text(world_path + ".state"));
	JsonObject *object = state.object();
	if (object == nullptr || !json_object_has_member(object, "sizes")) {
		return std::nullopt;
	}
	JsonObject *sizes = json_node_get_object(json_object_get_member(object, "sizes"));
	const std::string key = std::to_string(window);
	if (sizes == nullptr || !json_object_has_member(sizes, key.c_str())) {
		return std::nullopt;
	}
	JsonObject *size = json_node_get_object(json_object_get_member(sizes, key.c_str()));
	return Extent{static_cast<int>(member_int(size, "width").value_or(0)),
		static_cast<int>(member_int(size, "height").value_or(0))};
}

// The Photo is in front on the Mac from the start, behind a small window that the list leaves out
// (a Dock's, of layer 0): the first window kept is the one in front.
Result photo_is_in_front() {
	world.windows.insert(world.windows.begin(), preview_window());
	world.windows.insert(world.windows.begin(), {130, "Dock", "com.apple.dock", 160, "", 10, 300, 20, 20, 0, "#808080", ""});
	write_world();
	return after(0);
}

Result input_windows_open() {
	if (auto wait = wait_for(titled("Documents") != nullptr && titled("Todo") != nullptr
			&& titled("Menu bar") != nullptr && titled("Photo") != nullptr
			&& state_is("studio", remote::State::connected) && settled(), {.budget_ms = 20000})) {
		return *wait;
	}
	documents = titled("Documents");
	todo = titled("Todo");
	menu_bar = titled("Menu bar");
	photo_view = titled("Photo");
	check(documents != nullptr && todo != nullptr && photo_view != nullptr && menu_bar != nullptr,
		"the Mac's three windows and its menu bar are windows");
	if (documents == nullptr || todo == nullptr || photo_view == nullptr || menu_bar == nullptr) {
		return finish();
	}
	arrange_windows();
	place(*photo_view, 20, 260);
	return after(300);
}

bool input_windows_drawn(const Image &screen) {
	return wrong_probes(screen, placed(*documents), 1, documents_color) == 0
		&& wrong_probes(screen, placed(*photo_view), 1, preview_color) == 0
		&& wrong_menu_bar(screen, placed(*menu_bar), 1) == 0;
}

Result input_windows_are_drawn() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	if (auto wait = shot_until("input-windows", input_windows_drawn)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("input-windows");
	check(screen.has_value() && input_windows_drawn(*screen), "the windows are drawn, the Photo over Todo's corner on the Mac");
	return after(100);
}

// Todo's top left 90 columns and 70 rows lie under the Photo on the Mac. Its surface point (30.5, 30.5)
// is the Mac's pixel (480, 280) there.
constexpr int covered_x = 480, covered_y = 280;

Point covered_point() {
	return on_screen(*todo, 30.5, 30.5);
}

// Where the press is, the release after it.
bool clicked(const Events &events, std::size_t from) {
	const std::size_t press = first_pointer(events, from, 1);
	return press < events.size() && first_pointer(events, press + 1, 0) < events.size();
}

Result a_wheel_over_a_covered_window() {
	mark = mac_log().size();
	const Point at = covered_point();
	move_to(at.x, at.y);
	wheel(120);
	return after(700);
}

// Where a wheel step's button goes down, the release after it.
bool wheeled(const Events &events, std::size_t from) {
	const std::size_t down = first_pointer(events, from, 16);
	return down < events.size() && first_pointer(events, down + 1, 0) < events.size();
}

Result the_wheel_raises_first() {
	if (auto wait = wait_for(wheeled(mac_log(), mark))) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t raise = first_of(events, mark, Kind::raise), down = first_pointer(events, mark, 16);
	check(count_of(events, mark, Kind::raise) == 1 && raise < events.size() && events[raise].pid == 401
			&& events[raise].window == 102 && events[raise].ok,
		"a wheel step over the covered window raised that window, once");
	check(raise < down, "before the step reached the Mac");
	check(down < events.size() && std::abs(events[down].x - covered_x) <= 1 && std::abs(events[down].y - covered_y) <= 1,
		"at the Mac pixel under the pointer");
	return after(100);
}

Result the_photo_is_clicked() {
	mark = mac_log().size();
	const Point at = on_screen(*photo_view, 60.5, 50.5);
	click(at.x, at.y);
	return after(300);
}

// The Photo is in front on the Mac again, over Todo's corner.
Result the_photo_covers_todo_again() {
	if (auto wait = wait_for(clicked(mac_log(), mark))) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t raise = first_of(events, mark, Kind::raise);
	check(raise < events.size() && events[raise].pid == 402 && events[raise].window == preview_id && events[raise].ok,
		"a click on the Photo, which was behind, raised it");
	return after(600);
}

Result a_click_on_the_first_window_kept() {
	mark = mac_log().size();
	const Point at = on_screen(*photo_view, 60.5, 50.5);
	click(at.x, at.y);
	return after(700);
}

Result it_goes_without_a_raise() {
	const Events events = mac_log();
	check(clicked(events, mark), "a click on the first window the list keeps reached the Mac");
	check(count_of(events, mark, Kind::raise) == 0, "with no raise, whatever the list leaves out in front of it");
	return after(100);
}

Result a_click_on_a_covered_window() {
	mark = mac_log().size();
	const Point at = covered_point();
	click(at.x, at.y);
	return after(300);
}

Result the_raise_comes_first() {
	if (auto wait = wait_for(clicked(mac_log(), mark))) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t raise = first_of(events, mark, Kind::raise), press = first_pointer(events, mark, 1);
	check(count_of(events, mark, Kind::raise) == 1, std::format("the click raised the window once ({})",
		count_of(events, mark, Kind::raise)));
	check(raise < events.size() && events[raise].pid == 401 && events[raise].window == 102 && events[raise].ok,
		"Todo, of its app, and the Mac took it");
	check(raise < press, "before the press reached the Mac");
	check(press < events.size() && std::abs(events[press].x - covered_x) <= 1 && std::abs(events[press].y - covered_y) <= 1,
		"at the Mac pixel under the pointer");
	check(first_pointer(events, press + 1, 0) < events.size(), "and the release followed");
	return after(500);
}

// The shot `name`, taken by a shot_until, satisfies `ready`.
void check_shot(std::string_view name, const std::function<bool(const Image &)> &ready, std::string_view note) {
	std::optional<Image> screen = read_shot(name);
	check(screen.has_value() && ready(*screen), note);
}

bool todo_is_whole(const Image &screen) {
	return wrong_probes(screen, placed(*todo), 1, notes_color) == 0;
}

Result the_raised_window_is_drawn_whole() {
	if (auto wait = shot_until("raised", todo_is_whole)) {
		return *wait;
	}
	check(count_of(mac_log(), mark, Kind::raise) == 1, "and nothing raised it again");
	check_shot("raised", todo_is_whole, "Todo shows its corner now: the Mac drew it in front");
	return after(100);
}

Result a_click_on_the_window_in_front() {
	mark = mac_log().size();
	const Point at = on_screen(*todo, 100.5, 80.5);
	click(at.x, at.y);
	return after(700);
}

Result no_raise_for_it() {
	const Events events = mac_log();
	check(clicked(events, mark), "a click on the window in front reached the Mac");
	check(count_of(events, mark, Kind::raise) == 0, "without a raise");
	return after(100);
}

// ---- keys ----

Result the_keyboard_goes_to_documents() {
	server->focus.focus_view(documents);
	return after(300);
}

const KeyRun typed_a = {{97, true}, {97, false}};
const KeyRun alt_c = {{65513, true}, {99, true}, {99, false}, {65513, false}};
const KeyRun ctrl_c = {{65507, true}, {99, true}, {99, false}, {65507, false}};

Result keys_are_typed() {
	mark = mac_log().size();
	tap(KEY_A);
	chord(KEY_C, mods::alt);
	chord(KEY_C, mods::ctrl);
	return after(500);
}

Result keys_arrive() {
	if (auto wait = wait_for(keys_hold(mac_log(), mark, ctrl_c))) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t raise = first_of(events, mark, Kind::raise), key = first_of(events, mark, Kind::key);
	check(count_of(events, mark, Kind::raise) == 1 && raise < events.size() && events[raise].pid == 400
			&& events[raise].window == 101 && events[raise].ok,
		"a key for a window not in front raised that window, once");
	check(raise < key, "before the key reached the Mac");
	check(keys_hold(events, mark, typed_a), "a typed a is the keysym a (97), pressed and released");
	check(keys_hold(events, mark, alt_c), "Alt+C is Alt_L (65513) held over c (99): Command+C");
	check(keys_hold(events, mark, ctrl_c), "Ctrl+C is Control_L (65507) held over c: Control+C");
	return after(100);
}

// ---- closing ----

// A key and a button are held on the Photo as the Mac closes it: its window goes with them held.
Result keys_and_a_button_are_held_on_the_photo() {
	mark = mac_log().size();
	const Point at = on_screen(*photo_view, 40.5, 40.5);
	move_to(at.x, at.y);
	server->focus.focus_view(photo_view);
	button(BTN_LEFT, true);
	key(KEY_LEFTCTRL, true);
	key(KEY_B, true);
	return after(400);
}

// A second close right behind the first, as a double click on the close button sends: the Mac is
// asked once, and the Mac's refusal of a second would be told as a failure to close.
Result the_photo_is_closed() {
	// the Photo is behind Documents now: its input waits for the raise
	if (auto wait = wait_for(keys_hold(mac_log(), mark, {{65507, true}, {98, true}}) && !all_let_go(mac_log(), mark))) {
		return *wait;
	}
	check(keys_hold(mac_log(), mark, {{65507, true}, {98, true}}), "the Control and b the user holds went down on the Mac");
	check(!all_let_go(mac_log(), mark), "and the button is down");
	notified_before = notifications.count("NOTIFY");
	photo_view->close();
	photo_view->close();
	return after(300);
}

// What the user holds on the Photo goes up as the Mac closes it, and the Control still held goes
// down again as the keyboard comes to the next of the Mac's windows.
const KeyRun let_go_then_held_again = {{98, false}, {65507, false}, {65507, true}};

bool photo_let_go(const Events &events) {
	const std::size_t closed = first_of(events, mark, Kind::close);
	return closed < events.size() && first_pointer(events, closed + 1, 0) < events.size()
		&& keys_hold(events, closed + 1, let_go_then_held_again);
}

Result the_mac_closes_it() {
	if (auto wait = wait_for(titled("Photo") == nullptr && windows_of("studio").size() == 3 && settled()
			&& photo_let_go(mac_log()))) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t closed = first_of(events, mark, Kind::close);
	check(closed < events.size() && first_pointer(events, closed + 1, 0) < events.size()
			&& keys_hold(events, closed + 1, {{98, false}, {65507, false}}),
		"the window going with a key and a button held let both go on the Mac");
	check(keys_hold(events, closed + 1, let_go_then_held_again)
			&& server->seat->keyboard_state.focused_surface == documents->surface(),
		"and the Control still held went down again as the keyboard came to Documents");
	key(KEY_B, false);
	key(KEY_LEFTCTRL, false);
	button(BTN_LEFT, false);
	check(count_of(events, mark, Kind::close) == 1 && closed < events.size() && events[closed].pid == 402
			&& events[closed].window == preview_id && events[closed].ok,
		"closing the window twice asked the Mac once to close the Photo of Preview, and it did");
	check(state_closed(preview_id), "the Mac's state lists it as closed");
	check(titled("Photo") == nullptr, "and the window is gone here");
	check(titled("Documents") == documents && titled("Todo") == todo, "the others stay");
	check(notifications.count("NOTIFY") == notified_before, "the Mac was not said to have refused the second close");
	photo_view = nullptr;
	return after(100);
}

Result the_menu_bar_is_closed() {
	mark = mac_log().size();
	menu_bar->close();
	return after(800);
}

Result the_menu_bar_stays() {
	check(count_of(mac_log(), mark, Kind::close) == 0, "closing the menu bar asked the Mac for nothing");
	check(titled("Menu bar") == menu_bar, "and it is still a window");
	return after(100);
}

// ---- sizing ----

constexpr Extent sized = {260, 190}, fixed_asked = {400, 300}, dragged = {340, 240}, dragged_slowly = {260, 190};

Result todo_is_sized() {
	mark = mac_log().size();
	todo->configure_size(sized.width, sized.height);
	return after(300);
}

Result the_mac_sizes_it() {
	if (auto wait = wait_for(content_of(*todo) == sized && state_size(102) == sized && settled())) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t resize = first_of(events, mark, Kind::resize);
	check(count_of(events, mark, Kind::resize) == 1 && resize < events.size() && events[resize].pid == 401
			&& events[resize].window == 102 && events[resize].width == sized.width
			&& events[resize].height == sized.height && events[resize].ok,
		"sizing the window asked the Mac for that size, once, and it took it");
	check(state_size(102) == sized, "the Mac's state holds the size");
	check(content_of(*todo) == sized, "and the window is that size");
	return after(100);
}

Result a_fixed_window_is_told_so() {
	mac_window(101).resizable = false;
	write_world();
	return after(300);
}

Result a_fixed_window_is_sized() {
	mark = mac_log().size();
	documents->configure_size(fixed_asked.width, fixed_asked.height);
	return after(300);
}

Result the_mac_refuses_the_size() {
	if (auto wait = wait_for(first_of(mac_log(), mark, Kind::resize) < mac_log().size()
			&& content_of(*documents) == Extent{300, 200} && settled())) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t resize = first_of(events, mark, Kind::resize);
	check(resize < events.size() && events[resize].pid == 400 && events[resize].window == 101
			&& events[resize].width == fixed_asked.width && events[resize].height == fixed_asked.height
			&& !events[resize].ok,
		"a window the Mac cannot size was asked, and refused");
	check(content_of(*documents) == Extent(300, 200), "and is the Mac's size again");
	check(!state_size(101).has_value(), "the Mac's state holds no size for it");
	mac_window(101).resizable = true;
	write_world();
	return after(300);
}

// The focus moving to another window and back sends the refused window its size again; that is not
// the user sizing it.
Result the_focus_moves_away() {
	mark = mac_log().size();
	server->focus.focus_view(todo);
	return after(300);
}

Result the_focus_comes_back() {
	server->focus.focus_view(documents);
	return after(500);
}

Result the_refused_size_is_not_asked_again() {
	check(count_of(mac_log(), mark, Kind::resize) == 0, "the Mac was not asked for the refused size again");
	check(content_of(*documents) == Extent(300, 200), "and the window is still the Mac's size");
	return after(100);
}

// ---- sizing by the pointer ----

// Super+right-drag from the bottom right of Todo, +80 and +50 in ten motions; the slow one goes back
// by the same, so that Todo stays whole on the Mac's screen.
Point drag_from;
int drag_motion = 0, resizes_so_far = 0;

void drag_begins() {
	mark = mac_log().size();
	const Extent now = content_of(*todo);
	drag_from = on_screen(*todo, now.width * 0.8, now.height * 0.8);
	key(KEY_LEFTMETA, true);
	move_to(drag_from.x, drag_from.y);
	button(BTN_RIGHT, true);
}

void drag_moves(int motion, int direction) {
	move_to(drag_from.x + 8.0 * motion * direction, drag_from.y + 5.0 * motion * direction);
}

void drag_ends() {
	button(BTN_RIGHT, false);
	key(KEY_LEFTMETA, false);
}

// The ten motions at once.
Result super_right_drag() {
	drag_begins();
	for (int i = 1; i <= 10; i++) {
		drag_moves(i, 1);
	}
	drag_ends();
	return after(300);
}

// The same at the pace of a hand: a motion every 120 ms, the Mac answering in between.
Result a_slow_super_right_drag() {
	if (drag_motion == 0) {
		drag_begins();
	}
	drag_moves(++drag_motion, -1);
	if (drag_motion < 10) {
		return again(120);
	}
	drag_motion = 0;
	drag_ends();
	return after(300);
}

Result the_drag_lands(Extent wanted) {
	if (auto wait = wait_for(content_of(*todo) == wanted && state_size(102) == wanted && settled())) {
		return *wait;
	}
	resizes_so_far = count_of(mac_log(), mark, Kind::resize);
	return after(1500);
}

Result nothing_follows_the_drag(Extent wanted) {
	const Events events = mac_log();
	std::size_t last = events.size();
	for (std::size_t i = mark; i < events.size(); i++) {
		if (events[i].kind == Kind::resize) {
			last = i;
		}
	}
	check(last < events.size() && events[last].pid == 401 && events[last].window == 102
			&& events[last].width == wanted.width && events[last].height == wanted.height && events[last].ok,
		"the last size the Mac was asked for is the one the drag ended on");
	check(state_size(102) == wanted && content_of(*todo) == wanted, "the Mac's state and the window agree on it");
	check(count_of(events, mark, Kind::resize) == resizes_so_far,
		std::format("and no more sizes were asked for after it came ({} then, {} now)", resizes_so_far,
			count_of(events, mark, Kind::resize)));
	return after(100);
}

// ---- a close the Mac refuses ----

// A notification's body is markup, so the program escapes & and > in what it says.
constexpr const char *refused_line = R"(NOTIFY wayland-canvas-remote | Studio | The Mac did not close "Documents" of Finder: Accessibility is not granted to the SSH side. Grant Accessibility to /usr/libexec/sshd-keygen-wrapper: System Settings &gt; Privacy &amp; Security &gt; Accessibility, press +, then Cmd+Shift+G and type that path.)";

Result accessibility_is_revoked() {
	world.accessibility = false;
	write_world();
	return after(300);
}

Result a_close_is_refused() {
	mark = mac_log().size();
	documents->close();
	return after(300);
}

// With the raise refused, a click on a window behind cannot reach it: the press is dropped. `mark`
// stays at the close that was refused before it, which the next step reads.
std::size_t click_mark = 0;

Result a_click_on_a_window_behind() {
	click_mark = mac_log().size();
	const Point at = on_screen(*todo, 100.5, 80.5);
	click(at.x, at.y);
	return after(300);
}

Result the_raise_is_refused() {
	if (auto wait = wait_for(first_of(mac_log(), click_mark, Kind::raise) < mac_log().size())) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t raise = first_of(events, click_mark, Kind::raise);
	check(raise < events.size() && events[raise].pid == 401 && events[raise].window == 102 && !events[raise].ok,
		"the Mac was asked to raise Todo, and refused");
	return after(400);
}

Result the_press_never_comes() {
	const Events events = mac_log();
	check(count_of(events, click_mark, Kind::raise) == 1, "the click asked for one raise");
	check(first_pointer(events, click_mark, 1) == events.size(), "and its press never reached the Mac");
	return after(100);
}

Result the_user_is_told() {
	if (auto wait = wait_for(notifications.said_line(refused_line))) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t closed = first_of(events, mark, Kind::close);
	check(closed < events.size() && events[closed].pid == 400 && events[closed].window == 101 && !events[closed].ok,
		"the Mac was asked to close the window, and refused");
	check(notifications.said_line(refused_line), "a notification says why, with the steps to take");
	check(titled("Documents") == documents, "and the window stays");
	notified_before = notifications.count("NOTIFY");
	world.accessibility = true;
	write_world();
	return after(300);
}

// ---- the clipboard ----

constexpr const char *text_here = "text from here", *text_on_the_mac = "text on the Mac";

Result another_app_opens() {
	spawn("foot -T other sh -c 'exec sleep 600'");
	return after(500);
}

Result it_is_placed() {
	if (auto wait = wait_for(titled("other") != nullptr && settled())) {
		return *wait;
	}
	other = titled("other");
	check(other != nullptr, "a window of another app is open");
	if (other == nullptr) {
		return finish();
	}
	place(*other, 900, 60);
	return after(300);
}

int sends_before = 0;

Result it_copies_and_a_mac_window_is_clicked() {
	const Point there = on_screen(*other, 40, 40);
	click(there.x, there.y);
	own_selection_text(text_here);
	const Point at = on_screen(*todo, 100.5, 80.5);
	click(at.x, at.y);
	return after(500);
}

Result the_mac_has_the_text() {
	const std::string pasteboard = world_path + ".pasteboard";
	if (auto wait = wait_for(read_text(pasteboard) == text_here)) {
		return *wait;
	}
	check(read_text(pasteboard) == text_here,
		std::format("text copied in another window is on the Mac's pasteboard once a Mac window has the keyboard ({})",
			read_text(pasteboard)));
	check(selection_sends() > 0, "the owner of the selection was asked for its text");
	return after(100);
}

Result the_mac_copies() {
	world.pasteboard = text_on_the_mac;
	write_world();
	return after(500);
}

Result the_keyboard_leaves() {
	const Point there = on_screen(*other, 40, 40);
	click(there.x, there.y);
	return after(300);
}

Result the_text_comes_here() {
	if (auto wait = wait_for(selection_is_a_clients())) {
		return *wait;
	}
	check(selection_is_a_clients(), "text copied on the Mac is the selection here once the keyboard has left its window");
	ask_selection();
	return after(100);
}

Result the_text_is_the_macs() {
	if (auto wait = wait_for(selection_read())) {
		return *wait;
	}
	check(selection_text() == text_on_the_mac, std::format("and it is the Mac's text ({})", selection_text()));
	return after(100);
}

// ---- the cursor and the scroll, over a Mac window ----

// Todo's surface point (100.5, 80.5) is the Mac's pixel (550, 330).
constexpr int over_x = 550, over_y = 330;
// The output pixel the pointer is on, which is where the Mac's arrow has its tip: the layout pixel
// times the output's scale.
int pointer_px = 0, pointer_py = 0;

bool arrow_at_pointer(const Image &screen) {
	return standin_arrow_off_near(screen, pointer_px, pointer_py) == 0;
}

Result the_pointer_moves_over_a_mac_window() {
	const Point at = on_screen(*todo, 100.5, 80.5);
	const int x = static_cast<int>(std::lround(at.x)), y = static_cast<int>(std::lround(at.y));
	pointer_px = x * output_scale;
	pointer_py = y * output_scale;
	move_to(x, y);
	return after(300);
}

Result it_is_the_macs_arrow() {
	if (auto wait = shot_with_cursor_until("cursor", arrow_at_pointer)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("cursor");
	check(screen.has_value() && arrow_at_pointer(*screen),
		"the pointer over a Mac window is the Mac's arrow, tip at the pointer");
	return after(100);
}

Result the_pointer_moves_over_another_app() {
	const Point at = on_screen(*other, 60, 60);
	move_to(at.x, at.y);
	return after(300);
}

bool arrow_is_gone(const Image &screen) {
	return standin_arrow_off_near(screen, pointer_px, pointer_py) > 0;
}

Result it_is_not_the_macs_arrow() {
	if (auto wait = shot_with_cursor_until("cursor-away", arrow_is_gone)) {
		return *wait;
	}
	check_shot("cursor-away", arrow_is_gone, "over another app's window the Mac's window shows no arrow");
	return after(100);
}

Result a_wheel_step_goes_down_and_up() {
	const Point at = on_screen(*todo, 100.5, 80.5);
	move_to(at.x, at.y);
	mark = mac_log().size();
	wheel(120);
	wheel(-120);
	return after(500);
}

Result the_steps_arrive() {
	if (auto wait = wait_for(pointers_with(mac_log(), mark, 16) >= 1 && pointers_with(mac_log(), mark, 8) >= 1)) {
		return *wait;
	}
	const Events events = mac_log();
	check(pointers_with(events, mark, 16) == 1 && pointers_with(events, mark, 8) == 1,
		"a wheel step down is the button mask 16 and one up is 8, once each");
	check(first_pointer(events, mark, 16) < first_pointer(events, mark, 8), "down first, as it was turned");
	check(pointers_all_at(events, mark, over_x, over_y), "at the Mac pixel under the pointer");
	return after(100);
}

Result a_touchpad_scrolls_a_step() {
	mark = mac_log().size();
	touchpad_scroll(20);
	return after(500);
}

Result one_step_arrives() {
	if (auto wait = wait_for(pointers_with(mac_log(), mark, 16) >= 1)) {
		return *wait;
	}
	const Events events = mac_log();
	check(pointers_with(events, mark, 16) == 1 && pointers_with(events, mark, 8) == 0,
		"20 px of finger travel is one step down, with 5 px left over");
	check(pointers_all_at(events, mark, over_x, over_y), "at the Mac pixel under the pointer");
	return after(100);
}

Result a_touchpad_scrolls_three_steps() {
	mark = mac_log().size();
	touchpad_scroll(40);
	return after(500);
}

Result three_steps_arrive() {
	if (auto wait = wait_for(pointers_with(mac_log(), mark, 16) >= 3)) {
		return *wait;
	}
	const Events events = mac_log();
	check(pointers_with(events, mark, 16) == 3 && pointers_with(events, mark, 8) == 0,
		"40 px more, with the 5 left over, are three steps down");
	check(pointers_all_at(events, mark, over_x, over_y), "at the Mac pixel under the pointer");
	return after(100);
}

Result a_touchpad_scrolls_up() {
	mark = mac_log().size();
	touchpad_scroll(-30);
	return after(500);
}

Result two_steps_up_arrive() {
	if (auto wait = wait_for(pointers_with(mac_log(), mark, 8) >= 2)) {
		return *wait;
	}
	const Events events = mac_log();
	check(pointers_with(events, mark, 8) == 2 && pointers_with(events, mark, 16) == 0,
		"30 px back is two steps up");
	check(pointers_all_at(events, mark, over_x, over_y), "at the Mac pixel under the pointer");
	return after(100);
}

// ---- the same on a second output ----

Point second_point;

Result the_pointer_is_on_the_second_output() {
	Output *second = second_output();
	if (second == nullptr) {
		return finish();
	}
	const Placed at = placed_on(*second, *todo);
	second_point = {at.x + 100.5, at.y + 80.5};
	mark = mac_log().size();
	click(second_point.x, second_point.y);
	wheel(120);
	return after(500);
}

Result the_second_output_reaches_the_mac() {
	if (auto wait = wait_for(pointers_with(mac_log(), mark, 16) >= 1)) {
		return *wait;
	}
	const Events events = mac_log();
	check(clicked(events, mark), "a click on the second output's picture of Todo reached the Mac");
	check(pointer_was(events, mark, over_x, over_y, 1) && pointer_was(events, mark, over_x, over_y, 16),
		"at the same Mac pixel, and so did a wheel step");
	check(pointers_all_at(events, mark, over_x, over_y), "and nowhere else");
	return after(100);
}

bool arrow_on_the_second_output(const Image &screen) {
	return standin_arrow_off_near(screen, static_cast<int>(std::lround(second_point.x)),
		static_cast<int>(std::lround(second_point.y))) == 0;
}

Result the_second_output_draws_the_arrow() {
	if (auto wait = shot_with_cursor_until("second-cursor", arrow_on_the_second_output)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("second-cursor");
	check(screen.has_value() && arrow_on_the_second_output(*screen), "the second output draws the Mac's arrow under the pointer");
	return after(100);
}

// ---- two windows of one app with no title ----

// A Terminal's windows have no title, so both are named for their app here and only the Mac's
// window id tells them apart: a size and a close of the second reach the second. Each has a size of
// its own to be found by.
constexpr int shell_pid = 403, first_shell = 131, second_shell = 132;
constexpr Extent first_shell_size = {200, 160}, second_shell_size = {180, 120}, second_shell_sized = {260, 150};
View *first_view = nullptr, *second_view = nullptr;

MacWindow shell_window(int id, int x, Extent size, const char *color) {
	return {id, "Terminal", "com.apple.Terminal", shell_pid, "", x, 300, size.width, size.height, 0, color, ""};
}

std::vector<View *> shells() {
	std::vector<View *> found;
	for (View *view : windows_of("studio")) {
		if (std::string_view(view->shell_app_id()).ends_with(".com.apple.Terminal")) {
			found.push_back(view);
		}
	}
	return found;
}

View *shell_of(Extent size) {
	for (View *view : shells()) {
		if (content_of(*view) == size) {
			return view;
		}
	}
	return nullptr;
}

Result two_untitled_windows_open() {
	world.windows.insert(world.windows.begin(), shell_window(first_shell, 20, first_shell_size, "#44aa88"));
	world.windows.insert(world.windows.begin(), shell_window(second_shell, 250, second_shell_size, "#aa4488"));
	write_world();
	return after(300);
}

Result they_open_here() {
	if (auto wait = wait_for(shell_of(first_shell_size) != nullptr && shell_of(second_shell_size) != nullptr
			&& settled())) {
		return *wait;
	}
	first_view = shell_of(first_shell_size);
	second_view = shell_of(second_shell_size);
	check(first_view != nullptr && second_view != nullptr, "both windows open here");
	if (first_view == nullptr || second_view == nullptr) {
		return finish();
	}
	check(shells().size() == 2, "as two windows");
	check(first_view->shell_title() != nullptr && std::string_view(first_view->shell_title()) == "Terminal"
			&& second_view->shell_title() != nullptr && std::string_view(second_view->shell_title()) == "Terminal",
		"each named for its app");
	return after(100);
}

Result the_second_is_sized() {
	mark = mac_log().size();
	second_view->configure_size(second_shell_sized.width, second_shell_sized.height);
	return after(300);
}

Result the_mac_sizes_the_second() {
	if (auto wait = wait_for(content_of(*second_view) == second_shell_sized
			&& state_size(second_shell) == second_shell_sized && settled())) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t resize = first_of(events, mark, Kind::resize);
	check(count_of(events, mark, Kind::resize) == 1 && resize < events.size() && events[resize].pid == shell_pid
			&& events[resize].window == second_shell && events[resize].width == second_shell_sized.width
			&& events[resize].height == second_shell_sized.height && events[resize].ok,
		"sizing the second window asked the Mac to size window 132 of the Terminal, once, and it did");
	check(state_size(second_shell) == second_shell_sized && !state_size(first_shell).has_value(),
		"the Mac's state holds the size for the second window alone");
	check(content_of(*second_view) == second_shell_sized && content_of(*first_view) == first_shell_size,
		"the second window is that size and the first is as it was");
	return after(100);
}

Result the_second_is_closed() {
	mark = mac_log().size();
	second_view->close();
	return after(300);
}

Result the_mac_closes_the_second() {
	if (auto wait = wait_for(shells().size() == 1 && settled())) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t closed = first_of(events, mark, Kind::close);
	check(count_of(events, mark, Kind::close) == 1 && closed < events.size() && events[closed].pid == shell_pid
			&& events[closed].window == second_shell && events[closed].ok,
		"closing the second window asked the Mac to close window 132 of the Terminal, once, and it did");
	check(state_closed(second_shell) && !state_closed(first_shell), "the Mac's state lists the second as closed alone");
	check(shells() == std::vector<View *>{first_view}, "and the first window is the one left here");
	return after(100);
}

Result the_first_is_closed() {
	mark = mac_log().size();
	first_view->close();
	return after(300);
}

Result the_mac_closes_the_first() {
	if (auto wait = wait_for(shells().empty() && settled())) {
		return *wait;
	}
	const Events events = mac_log();
	const std::size_t closed = first_of(events, mark, Kind::close);
	check(count_of(events, mark, Kind::close) == 1 && closed < events.size() && events[closed].pid == shell_pid
			&& events[closed].window == first_shell && events[closed].ok,
		"closing the first window asked the Mac to close window 131");
	check(titled("Documents") == documents && titled("Todo") == todo, "the other apps' windows stay");
	return after(100);
}

// ---- an account that does not share the clipboard, and a session that ends with input held ----

std::size_t private_mark = 0;

Result the_private_session_starts() {
	own_selection_text("kept here");
	sends_before = selection_sends();
	start_session("private");
	return after(300);
}

Result the_private_windows_open() {
	if (auto wait = wait_for(titled("Documents") != nullptr && titled("Todo") != nullptr
			&& state_is("private", remote::State::connected) && settled(), {.budget_ms = 20000})) {
		return *wait;
	}
	documents = titled("Documents");
	todo = titled("Todo");
	menu_bar = titled("Menu bar");
	check(documents != nullptr && todo != nullptr && menu_bar != nullptr, "the private account's windows are open");
	if (documents == nullptr || todo == nullptr || menu_bar == nullptr) {
		return finish();
	}
	arrange_windows();
	return after(300);
}

// The keyboard comes to a Mac window of the account while another client owns the selection, and
// the user holds a key and a button as the session ends.
Result the_keyboard_enters_with_input_held() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	private_mark = mac_log().size();
	const Point at = on_screen(*documents, 100.5, 80.5);
	move_to(at.x, at.y);
	button(BTN_LEFT, true);
	key(KEY_B, true);
	return after(1000);
}

Result the_selection_was_not_read() {
	check(server->seat->keyboard_state.focused_surface == documents->surface(), "a Mac window has the keyboard");
	check(selection_sends() == sends_before,
		"an account that does not share the clipboard never asks the selection's owner for its text");
	check(!all_let_go(mac_log(), private_mark), "the key and the button are down on the Mac");
	kill(session.pid(), SIGTERM);
	return after(300);
}

// What the user holds when the session ends is let go on the Mac before the connection closes.
Result the_private_session_ends() {
	if (auto wait = wait_for(!session.running() && windows_of("private").empty() && settled())) {
		return *wait;
	}
	check_ended("private", "Disconnected");
	check(all_let_go(mac_log(), private_mark), "the key and the button held at the end were let go on the Mac");
	key(KEY_B, false);
	button(BTN_LEFT, false);
	return finish();
}

bool start_standins(const std::string &variant) {
	python_command = std::getenv("CANVAS_STANDIN_PYTHON");
	mac_command = std::getenv("CANVAS_MAC_STANDIN");
	runtime_path = tmp_root() + "/rw-" + variant;
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	if (!start_private_buses(tmp_root() + "/sb-rw-" + variant)) {
		return false;
	}
	std::vector<std::string> argv = {python_command, std::getenv("CANVAS_SECRETS_STANDIN")};
	std::string json = R"({"version": 1, "accounts": [)";
	for (const Account &account : accounts) {
		argv.insert(argv.end(), {"--item", std::format("application=wayland-canvas-remote,account={}:{}", account.id, password)});
		json += std::format(R"({}{{"id": "{}", "name": "{}", "system": "macos", "address": "{}", "user": "marek", )"
			R"("windows": "one-by-one", "connection": "{}", "clipboard": {}}})",
			&account == accounts ? "" : ", ", account.id, account.name, address, account.connection, account.clipboard);
	}
	json += "]}";
	std::string accounts_file = std::format("{}/wayland-canvas/plugins/canvas.remote/accounts.json", std::getenv("XDG_STATE_HOME"));
	mkdir_p(accounts_file.substr(0, accounts_file.rfind('/')));
	write_file(accounts_file, json);
	if (!secrets.start(argv) || !secrets.prints("READY", 5000)
			|| !notifications.start({python_command, std::getenv("CANVAS_NOTIFICATIONS_STANDIN")})
			|| !notifications.prints("READY", 5000)) {
		std::fprintf(stderr, "remotewindows: a stand-in service did not start\n");
		return false;
	}
	world_path = scratch() + "/world.json";
	log_path = scratch() + "/input.jsonl";
	ssh_log_path = scratch() + "/ssh.log";
	reset_world();
	world.scale = variant == "scale2" ? 2 : 1;
	write_world();
	// bin/ssh stands behind a wrapper that writes down each command line it was given
	std::string wrapper = scratch_dir("bin");
	write_script(wrapper + "/ssh", std::format("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '{}'\nexec '{}' \"$@\"\n",
		ssh_log_path, std::getenv("CANVAS_SSH_STANDIN")));
	put_first_on_path(wrapper);
	setenv("CANVAS_STANDIN_MAC", world_path.c_str(), 1);
	// an account that connects directly reaches Screen Sharing on its own: the connect shim sends it
	// to the stand-in
	run_script = scratch() + "/run-session.sh";
	write_script(run_script, std::format("#!/bin/sh\nLD_PRELOAD='{}' exec '{}' connect \"$1\"\n",
		std::getenv("CANVAS_CONNECT_REDIRECT_SO"), std::getenv("CANVAS_REMOTE_SESSION")));
	mac.start({python_command, mac_command, "--world", world_path, "--port-file", scratch() + "/port", "--log", log_path});
	for (int i = 0; i < 100 && !file_exists(world_path + ".port"); i++) {
		usleep(50'000);
	}
	if (!file_exists(world_path + ".port")) {
		std::fprintf(stderr, "remotewindows: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

} // namespace

int main(int argc, char **argv) {
	std::string variant = argc > 1 ? argv[1] : "windows";
	if (variant != "windows" && variant != "scale2" && variant != "fallbacks" && variant != "input") {
		std::fprintf(stderr, "remotewindows: no variant %s\n", variant.c_str());
		return 2;
	}
	if (!begin("remotewindows" + std::string(variant == "windows" ? "" : "-" + variant),
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_STANDIN_PYTHON", "CANVAS_MAC_STANDIN",
				"CANVAS_SECRETS_STANDIN", "CANVAS_NOTIFICATIONS_STANDIN", "CANVAS_SSH_STANDIN",
				"CANVAS_CONNECT_REDIRECT_SO"})) {
		return 2;
	}
	if (!start_standins(variant)) {
		stop_private_buses();
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	std::vector<Step> steps;
	if (variant == "windows") {
		steps = {
			{"devices", devices, true},
			{"the session starts", session_starts, true},
			{"the windows open", windows_open},
			{"the windows are drawn", windows_are_drawn},
			{"icons arrive", icons_arrive},
			{"a window opens", a_window_opens},
			{"it opens here", it_opens_here},
			{"it is drawn", it_is_drawn},
			{"a covered window changes", a_covered_window_changes},
			{"the covered part keeps its pixels", covered_part_keeps_its_pixels},
			{"the window closes", the_window_closes},
			{"it closes here", it_closes_here},
			{"a window is retitled", a_window_is_retitled},
			{"it is retitled here", it_is_retitled_here},
			{"a window is resized", a_window_is_resized},
			{"it is resized here", it_is_resized_here},
			{"the Mac locks", the_mac_locks},
			{"its screen is a window", its_screen_is_a_window},
			{"the Mac unlocks", the_mac_unlocks},
			{"its windows return", its_windows_return},
			{"a second output", a_second_output},
			{"its camera looks at them", its_camera_looks_at_them},
			{"the same windows are drawn", the_same_windows_are_drawn},
			{"disconnect", disconnect},
			{"disconnected", disconnected},
		};
	} else if (variant == "scale2") {
		steps = {
			{"devices", devices, true},
			{"output scale two", output_scale_two, true},
			{"the session starts", session_starts, true},
			{"the windows open", retina_windows_open},
			{"drawn one to one", drawn_one_to_one},
			{"the pointer moves over a Mac window", the_pointer_moves_over_a_mac_window},
			{"it is the Mac's arrow", it_is_the_macs_arrow},
			{"disconnect", disconnect},
			{"disconnected", disconnected},
		};
	} else if (variant == "input") {
		steps = {
			{"devices", devices, true},
			{"the Photo is in front", photo_is_in_front, true},
			{"the session starts", session_starts, true},
			{"the windows open", input_windows_open},
			{"the windows are drawn", input_windows_are_drawn},
			{"a click on the first window kept", a_click_on_the_first_window_kept},
			{"it goes without a raise", it_goes_without_a_raise},
			{"a click on a covered window", a_click_on_a_covered_window},
			{"the raise comes first", the_raise_comes_first},
			{"the raised window is drawn whole", the_raised_window_is_drawn_whole},
			{"a click on the window in front", a_click_on_the_window_in_front},
			{"no raise for it", no_raise_for_it},
			{"the photo is clicked", the_photo_is_clicked},
			{"the photo covers Todo again", the_photo_covers_todo_again},
			{"a wheel over a covered window", a_wheel_over_a_covered_window},
			{"the wheel raises first", the_wheel_raises_first},
			{"the keyboard goes to Documents", the_keyboard_goes_to_documents},
			{"keys are typed", keys_are_typed},
			{"keys arrive", keys_arrive},
			{"keys and a button are held on the photo", keys_and_a_button_are_held_on_the_photo},
			{"the photo is closed", the_photo_is_closed},
			{"the Mac closes it", the_mac_closes_it},
			{"the menu bar is closed", the_menu_bar_is_closed},
			{"the menu bar stays", the_menu_bar_stays},
			{"two untitled windows open", two_untitled_windows_open},
			{"they open here", they_open_here},
			{"the second is sized", the_second_is_sized},
			{"the Mac sizes the second", the_mac_sizes_the_second},
			{"the second is closed", the_second_is_closed},
			{"the Mac closes the second", the_mac_closes_the_second},
			{"the first is closed", the_first_is_closed},
			{"the Mac closes the first", the_mac_closes_the_first},
			{"Todo is sized", todo_is_sized},
			{"the Mac sizes it", the_mac_sizes_it},
			{"a fixed window is told so", a_fixed_window_is_told_so},
			{"a fixed window is sized", a_fixed_window_is_sized},
			{"the Mac refuses the size", the_mac_refuses_the_size},
			{"the focus moves away", the_focus_moves_away},
			{"the focus comes back", the_focus_comes_back},
			{"the refused size is not asked again", the_refused_size_is_not_asked_again},
			{"a Super+right-drag", super_right_drag},
			{"the drag lands", [] { return the_drag_lands(dragged); }},
			{"nothing follows the drag", [] { return nothing_follows_the_drag(dragged); }},
			{"a slow Super+right-drag", a_slow_super_right_drag},
			{"the slow drag lands", [] { return the_drag_lands(dragged_slowly); }},
			{"nothing follows the slow drag", [] { return nothing_follows_the_drag(dragged_slowly); }},
			{"Accessibility is revoked", accessibility_is_revoked},
			{"a close is refused", a_close_is_refused},
			{"a click on a window behind", a_click_on_a_window_behind},
			{"the raise is refused", the_raise_is_refused},
			{"the press never comes", the_press_never_comes},
			{"the user is told", the_user_is_told},
			{"another app opens", another_app_opens},
			{"it is placed", it_is_placed},
			{"it copies and a Mac window is clicked", it_copies_and_a_mac_window_is_clicked},
			{"the Mac has the text", the_mac_has_the_text},
			{"the Mac copies", the_mac_copies},
			{"the keyboard leaves", the_keyboard_leaves},
			{"the text comes here", the_text_comes_here},
			{"the text is the Mac's", the_text_is_the_macs},
			{"the pointer moves over a Mac window", the_pointer_moves_over_a_mac_window},
			{"it is the Mac's arrow", it_is_the_macs_arrow},
			{"the pointer moves over another app", the_pointer_moves_over_another_app},
			{"it is not the Mac's arrow", it_is_not_the_macs_arrow},
			{"a wheel step goes down and up", a_wheel_step_goes_down_and_up},
			{"the steps arrive", the_steps_arrive},
			{"a touchpad scrolls a step", a_touchpad_scrolls_a_step},
			{"one step arrives", one_step_arrives},
			{"a touchpad scrolls three steps", a_touchpad_scrolls_three_steps},
			{"three steps arrive", three_steps_arrive},
			{"a touchpad scrolls up", a_touchpad_scrolls_up},
			{"two steps up arrive", two_steps_up_arrive},
			{"a second output", a_second_output},
			{"its camera looks at them", its_camera_looks_at_them},
			{"the pointer is on the second output", the_pointer_is_on_the_second_output},
			{"the second output reaches the Mac", the_second_output_reaches_the_mac},
			{"the second output draws the arrow", the_second_output_draws_the_arrow},
			{"disconnect", disconnect},
			{"disconnected", [] { return studio_over([] { return after(0); }); }},
			{"the private session starts", the_private_session_starts},
			{"its windows open", the_private_windows_open},
			{"the keyboard enters with a key and a button held", the_keyboard_enters_with_input_held},
			{"the selection was not read", the_selection_was_not_read},
			{"the private session ends", the_private_session_ends},
		};
	} else {
		steps = {
			{"devices", devices, true},
			{"a refused line starts", badline_starts, true},
			{"a refused line falls back", badline_falls_back},
			{"a refused line disconnects", disconnect_badline},
			{"a refused line ends", badline_ends},
			{"the script ending starts", ended_starts},
			{"the script ending shows windows", ended_shows_windows},
			{"the script ends", the_script_ends},
			{"the script ending falls back", ended_falls_back},
			{"the script ending disconnects", disconnect_ended},
			{"the script ending ends", ended_ends},
			{"a list with no display starts", no_display_starts},
			{"a list with no display falls back", no_display_falls_back},
			{"a list with no display disconnects", disconnect},
			{"a list with no display ends", no_display_ends},
			{"a picture of two displays starts", mismatch_starts},
			{"a picture of two displays falls back", mismatch_falls_back},
			{"a picture of two displays disconnects", disconnect},
			{"a picture of two displays ends", mismatch_ends},
			{"Remote Login refused starts", direct_starts},
			{"Remote Login refused falls back", direct_falls_back},
			{"Remote Login refused disconnects", disconnect_direct},
			{"Remote Login refused ends", direct_ends},
		};
	}
	int status = run(options, std::move(steps));
	stop_private_buses();
	return status;
}
