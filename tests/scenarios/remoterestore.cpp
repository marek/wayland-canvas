// End-to-end scenario for a remote session that is part of the restore at login
// (docs/intents/apps/remote-desktops.md, At login): the real compositor, the real shell with the
// canvas.remote plugin, the real wayland-canvas-remote, a stand-in Mac (remote-standins/mac.py and
// bin/ssh), a stand-in Secret Service and a stand-in notification server on private buses. Two runs
// of the compositor over one scratch state directory, each owning the session files:
//   logout   the account connects and the Mac's screen is its one window, moved to a box of its
//            own and fullscreen; the session logs out. session.json lists the window by its app id
//            `wayland-canvas-remote.<account id>`, and app-sessions.json names it `screen` in the
//            account's session, whose id the program keeps beside its state.
//   login    the next login, with the shell running. The control socket's state says a restore
//            waits for the account's window; the shell asked, saw that, and the plugin connected
//            the account once, which no click did; the window took its saved place and the restore
//            ended. The shell then reloads, as an edit of its config makes it, and connects nothing
//            now that no restore lasts. Run with `off`, the login's `restore = off` leaves nothing
//            waiting and nothing connects: no state file, no program, no ssh.
//   windows  the first run and the login again with an account that shows the Mac's windows one by
//            one: its two apps' windows and its menu bar are each moved to a box of their own and the
//            session logs out, which closes nothing on the Mac. session.json lists them by their app
//            ids and app-sessions.json names them `<bundle id>:<Mac window id>` and `menubar` in the
//            account's session. The login waits for each, the plugin connects the account, each
//            window lands at its own box by its name, and a window the Mac opened since opens as any
//            new window.
// The shell runs with canvas.remote and a probe of the scenario's own: every other plugin is
// switched off in shell.json, so no collector, bar or notification server of the user's world runs
// beside the one under test.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <json-glib/json-glib.h>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "canvas/desktop.h"
#include "core/box.h"
#include "core/config.h"
#include "core/fs.h"
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/control.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/mac_log.h"
#include "harness/run.h"
#include "platform/output.h"
#include "remote/session_id.h"
#include "remote/state_file.h"
#include "restore/app_sessions.h"
#include "restore/saved_session.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr const char *password = "hunter2";
constexpr const char *address = "192.0.2.10";
constexpr const char *account_id = "mac-mini";
constexpr const char *account_name = "Mac mini";
constexpr const char *app_key = "wayland-canvas-remote.mac-mini";
constexpr const char *window_name = "screen";
// The Mac's screen, in pixels at scale 1. On the 1280 x 720 output it is drawn 1152 x 720 (a
// factor of 1.44), between two black bars of 64.
constexpr int mac_w = 800, mac_h = 500;
constexpr double zoom = 1.44;
constexpr int bar = 64;
constexpr uint32_t window_a = 0x3366cc, window_b = 0xcc6633, backdrop = 0x20303f;
constexpr const char *windows_json = R"([
	{"id": 101, "app": "Finder", "pid": 400, "title": "Documents", "x": 100, "y": 80, "width": 300, "height": 200, "layer": 0, "color": "#3366cc"},
	{"id": 102, "app": "Notes", "pid": 401, "title": "Todo", "x": 450, "y": 250, "width": 200, "height": 150, "layer": 0, "color": "#cc6633"}])";
// Where the window is moved to before the first run ends: inside the desktop the screen shows,
// and not where a new window of this size would open.
constexpr int moved_x = 100, moved_y = 80;
constexpr int connect_budget_ms = 30'000;
constexpr int gone_budget_ms = 10'000;

// The windows variant: the Mac's windows one by one, each moved to the box of its own before the
// first run ends, and the menu bar among them. The Finder's two windows lead the table: by the
// next login they have swapped their titles, so that only their names, not their app or their
// titles, tell which place is which.
struct MacWindow {
	const char *title, *later_title, *app_id, *name;
	int x, y;
	wlr_box opened{}, box{};
};
MacWindow mac_windows[] = {
	{"Documents", "Downloads", "wayland-canvas-remote.mac-mini.com.apple.finder", "com.apple.finder:101", 100, 80},
	{"Downloads", "Documents", "wayland-canvas-remote.mac-mini.com.apple.finder", "com.apple.finder:104", 500, 60},
	{"Todo", "Todo", "wayland-canvas-remote.mac-mini.com.apple.Notes", "com.apple.Notes:102", 900, 400},
	{"Menu bar", "Menu bar", "wayland-canvas-remote.mac-mini.menubar", "menubar", 200, 600},
};
// A window the Mac has opened by the next login: no name of the session is its.
constexpr const char *photo_title = "Photo", *photo_app_id = "wayland-canvas-remote.mac-mini.com.apple.Preview";
constexpr const char *todo_json = R"({"id": 102, "app": "Notes", "bundle": "com.apple.Notes", "pid": 401, "title": "Todo", "x": 450, "y": 250, "width": 200, "height": 150, "layer": 0, "color": "#cc6633"})";
constexpr const char *photo_json = R"({"id": 103, "app": "Preview", "bundle": "com.apple.Preview", "pid": 402, "title": "Photo", "x": 300, "y": 100, "width": 240, "height": 160, "layer": 0, "color": "#8844aa"})";

std::string finder_json(int id, std::string_view title, int x, int y, int width, int height, std::string_view color) {
	return std::format(R"({{"id": {}, "app": "Finder", "bundle": "com.apple.finder", "pid": 400, "title": "{}", "x": {}, "y": {}, )"
		R"("width": {}, "height": {}, "layer": 0, "color": "{}"}})", id, title, x, y, width, height, color);
}

bool off = false;
bool one_by_one = false;
bool login_again = false; // the second run: the Mac is as it has become since

// The title a window of the windows variant has now.
const char *title_of(const MacWindow &window) {
	return login_again ? window.later_title : window.title;
}

Child secrets, notifications, mac, session, subscriber;
std::string world_path, log_path, ssh_log_path, runtime_path, probe_path;
std::string mac_command, python_command;
bool standins_made = false;

// What the first run leaves for the second to compare with.
wlr_box default_box{}, moved_box{};
bool had_own_desktop = false;
pid_t program_pid = 0;
int masters_before = 0; // the ssh masters the first run started
std::string ssh_before; // the ssh command lines the first run left
std::string ssh_after_login; // the ssh command lines once the login's session has ended

// The Mac's world: the screen's two windows, or with `one_by_one` its windows and menu bar. At the
// login again the Finder's windows have swapped their titles and the Mac has opened a window.
void write_world() {
	std::string windows = std::string(windows_json);
	if (one_by_one) {
		windows = std::format("[{}, {}, {}{}]", finder_json(101, title_of(mac_windows[0]), 100, 80, 300, 200, "#3366cc"),
			finder_json(104, title_of(mac_windows[1]), 30, 260, 260, 180, "#33aa55"), todo_json,
			login_again ? std::string(", ") + photo_json : "");
	}
	std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "refuse-login": false, "screen": {{"width": {}, "height": {}, "scale": 1}}, "menubar": {}, )"
		R"("windows": {}, "pasteboard": "", "cut-text": null, "drop": false, "ssh": {{"refuse": false}}}})",
		password, mac_w, mac_h, one_by_one, windows);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

std::optional<remote::SessionState> state_of() {
	return remote::parse_state(
		read_text(remote::state_path(runtime_path + "/wayland-canvas-remote", account_id)));
}

bool state_is(remote::State wanted) {
	std::optional<remote::SessionState> state = state_of();
	return state && state->state == wanted;
}

// The ssh masters started so far: one for each connect.
int masters() {
	return count_of(read_text(ssh_log_path), "-M -N -T -o ControlMaster=yes");
}

std::string state_directory() {
	return std::format("{}/{}", std::getenv("XDG_STATE_HOME"), config::session_state_dir);
}

std::string accounts_path() {
	return std::format("{}/wayland-canvas/plugins/canvas.remote/accounts.json",
		std::getenv("XDG_STATE_HOME"));
}

// ---- the world the runs share ----

void write_accounts() {
	std::string json = std::format(
		R"({{"version": 1, "accounts": [{{"id": "{}", "name": "{}", "system": "macos", "address": "{}", "user": "marek", "windows": "{}"}}]}})",
		account_id, account_name, address, one_by_one ? "one-by-one" : "one-screen");
	std::string path = accounts_path();
	mkdir_p(path.substr(0, path.rfind('/')));
	write_file(path, json);
}

// The Mac, its keyring, its notification server and the buses they stand on: started for each
// run, as a login finds them, with a runtime directory that holds nothing of the run before.
bool start_standins(std::string_view variant) {
	runtime_path = tmp_root() + "/rr-" + std::string(variant);
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	// What the shell does to the machine's settings goes to a file of the scenario's own.
	setenv("GSETTINGS_BACKEND", "keyfile", 1);
	if (!start_private_buses(tmp_root() + "/sb-rr-" + std::string(variant))) {
		return false;
	}
	std::vector<std::string> argv = {python_command, std::getenv("CANVAS_SECRETS_STANDIN"), "--item",
		std::format("application=wayland-canvas-remote,account={}:{}", account_id, password)};
	if (!secrets.start(argv) || !secrets.prints("READY", 5000)
			|| !notifications.start({python_command, std::getenv("CANVAS_NOTIFICATIONS_STANDIN")})
			|| !notifications.prints("READY", 5000)) {
		std::fprintf(stderr, "remoterestore: a stand-in service did not start\n");
		return false;
	}
	if (!standins_made) {
		world_path = scratch() + "/world.json";
		log_path = scratch() + "/input.jsonl";
		ssh_log_path = scratch() + "/ssh.log";
		write_world();
		write_accounts();
		// bin/ssh stands behind a wrapper that writes down each command line it was given
		std::string wrapper = scratch_dir("bin");
		write_script(wrapper + "/ssh", std::format("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '{}'\nexec '{}' \"$@\"\n",
			ssh_log_path, std::getenv("CANVAS_SSH_STANDIN")));
		put_first_on_path(wrapper);
		setenv("CANVAS_STANDIN_MAC", world_path.c_str(), 1);
		standins_made = true;
	}
	std::filesystem::remove(world_path + ".port");
	mac.start({python_command, mac_command, "--world", world_path, "--port-file", scratch() + "/port",
		"--log", log_path});
	for (int i = 0; i < 100 && !file_exists(world_path + ".port"); i++) {
		usleep(50'000);
	}
	if (!file_exists(world_path + ".port")) {
		std::fprintf(stderr, "remoterestore: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

// The Mac's windows, drawn into the screen as one window.
uint32_t rgb(const Image &screen, Point at) {
	return screen.pixel(static_cast<int>(std::lround(at.x)), static_cast<int>(std::lround(at.y))) & 0xffffff;
}

Point on_output(double x, double y) {
	return Point{bar + x * zoom, y * zoom};
}

bool mac_drawn(const Image &screen) {
	return rgb(screen, on_output(250, 180)) == window_a && rgb(screen, on_output(550, 325)) == window_b
		&& rgb(screen, on_output(20, 100)) == backdrop;
}

View *mac_view() {
	return titled(account_name);
}

// Whether the account has a window open, the screen's or one of the Mac's.
bool account_has_a_window() {
	const std::string windows = std::string(app_key) + ".";
	for (const View *view : server->views) {
		const char *app_id = view->shell_app_id();
		if (view->mapped && app_id != nullptr
				&& (std::string_view(app_id) == app_key || std::string_view(app_id).starts_with(windows))) {
			return true;
		}
	}
	return false;
}

// ---- what the control socket and the files say ----

struct Restore {
	bool reported = false; // an object with `active`
	bool active = false;
	std::vector<std::string> waiting;
};

Restore restore_in(JsonObject *object) {
	Restore restore;
	if (object == nullptr || !json_object_has_member(object, "active")) {
		return restore;
	}
	restore.reported = true;
	restore.active = json_object_get_boolean_member(object, "active") != 0;
	JsonNode *waiting = json_object_get_member(object, "waiting");
	if (waiting != nullptr && JSON_NODE_HOLDS_ARRAY(waiting)) {
		JsonArray *list = json_node_get_array(waiting);
		for (guint i = 0; i < json_array_get_length(list); i++) {
			restore.waiting.emplace_back(json_array_get_string_element(list, i));
		}
	}
	return restore;
}

// The `restore` of a `state` answer.
Restore restore_of_state(std::string_view text) {
	JsonAnswer answer(text);
	JsonObject *state = answer.object();
	JsonNode *node = state != nullptr ? json_object_get_member(state, "restore") : nullptr;
	return restore_in(node != nullptr && JSON_NODE_HOLDS_OBJECT(node) ? json_node_get_object(node)
		: nullptr);
}

// What the shell's probe wrote: the `restore` the compositor told it.
Restore restore_of_probe(std::string_view text) {
	JsonAnswer answer(text);
	return restore_in(answer.object());
}

// A restore waits for the account's window, or with its windows one by one for each of them.
bool waits_for_the_account(const Restore &restore) {
	if (!one_by_one) {
		return std::ranges::contains(restore.waiting, std::string(app_key));
	}
	return std::ranges::all_of(mac_windows, [&restore](const MacWindow &window) {
		return std::ranges::contains(restore.waiting, std::string(window.app_id));
	});
}

std::string list_of(const std::vector<std::string> &names) {
	std::string text;
	for (const std::string &name : names) {
		text += (text.empty() ? "" : ", ") + name;
	}
	return text;
}

struct WindowRow {
	std::string title, app_id, entry;
	std::optional<long long> desktop;
	bool focused = false;
};

std::vector<WindowRow> window_rows(std::string_view text) {
	std::vector<WindowRow> rows;
	JsonAnswer answer(text);
	JsonObject *state = answer.object();
	JsonArray *windows = state != nullptr ? json_object_get_array_member(state, "windows") : nullptr;
	for (guint i = 0; windows != nullptr && i < json_array_get_length(windows); i++) {
		JsonObject *row = json_array_get_object_element(windows, i);
		rows.push_back({.title = member_string(row, "title"), .app_id = member_string(row, "appId"),
			.entry = member_string(row, "entry"), .desktop = member_int(row, "desktop"),
			.focused = json_object_get_boolean_member(row, "focused") != 0});
	}
	return rows;
}

std::optional<restore::SavedSession> ended_session() {
	std::optional<std::string> text = fs::read_text_file(state_directory() + "/" + config::session_file);
	if (!text.has_value()) {
		return std::nullopt;
	}
	std::expected<restore::SavedSession, std::string> session = restore::from_json(*text);
	return session.has_value() ? std::optional{std::move(*session)} : std::nullopt;
}

std::optional<restore::SavedToplevel> kept_window(std::string_view id, std::string_view name) {
	std::optional<std::string> text = fs::read_text_file(state_directory() + "/" + config::app_sessions_file);
	if (!text.has_value()) {
		return std::nullopt;
	}
	std::expected<restore::AppSessions, std::string> sessions = restore::app_sessions_from_json(*text);
	const restore::SavedToplevel *window = sessions.has_value() ? sessions->find_toplevel(id, name)
		: nullptr;
	return window != nullptr ? std::optional{*window} : std::nullopt;
}

// ---- the first run: the account connects, and the session logs out ----

Result devices_and_the_session() {
	attach_pointer();
	attach_keyboard();
	session.start({std::getenv("CANVAS_REMOTE_SESSION"), "connect", account_id}, {.own_group = true});
	return after(300);
}

Result the_screen_opens_fullscreen() {
	View *view = mac_view();
	if (auto wait = wait_for(view != nullptr && view->mode == WindowMode::fullscreen && settled()
			&& state_is(remote::State::connected), {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(view != nullptr, "the Mac's screen is a window");
	if (view == nullptr) {
		return finish();
	}
	check(std::string_view(view->shell_app_id()) == app_key,
		"its app id is wayland-canvas-remote and the account's id");
	check(view->mode == WindowMode::fullscreen, "it opened fullscreen");
	check(state_is(remote::State::connected), "the session's state file says connected");
	check(remote::read_session_id(account_id).size() > 0, "the program kept the id of the account's session");
	default_box = view->saved;
	return after(100);
}

Result the_window_leaves_fullscreen() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	view->set_fullscreen(false);
	return after(300);
}

Result the_window_is_moved() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(view->mode == WindowMode::normal && view->content_box().width == default_box.width
			&& view->content_box().height == default_box.height && settled())) {
		return *wait;
	}
	check(view->mode == WindowMode::normal, "the window left fullscreen");
	view->move(moved_x, moved_y);
	return after(300);
}

Result the_window_goes_fullscreen_again() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(view->content_box().x == moved_x && view->content_box().y == moved_y
			&& view->content_box().width == default_box.width
			&& view->content_box().height == default_box.height)) {
		return *wait;
	}
	moved_box = view->content_box();
	check(moved_box.x == moved_x && moved_box.y == moved_y && !wlr_box_empty(&moved_box),
		std::format("the window stands at the box it was moved to ({},{} {}x{})", moved_box.x,
			moved_box.y, moved_box.width, moved_box.height));
	check(!(moved_box == default_box), "which is not where a new window of this size opens");
	view->set_fullscreen(true);
	return after(300);
}

Result it_is_fullscreen_with_its_box() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(view->mode == WindowMode::fullscreen && settled())) {
		return *wait;
	}
	check(view->mode == WindowMode::fullscreen, "the window is fullscreen again");
	check(view->saved == moved_box, "leaving fullscreen goes back to the box it was moved to");
	had_own_desktop = server->canvas.fullscreen_desktops.own_desktop(*view) != nullptr;
	return after(100);
}

Result the_session_logs_out() {
	return quit_by_msg("logout");
}

// What the logout left: the window in both files, the session's id beside its state, and the
// program ended quietly.
void check_the_logout() {
	std::optional<restore::SavedSession> ended = ended_session();
	check(ended.has_value() && ended->windows.size() == 1, "session.json lists the one window");
	if (ended.has_value() && ended->windows.size() == 1) {
		const restore::SavedWindow &window = ended->windows[0];
		check(window.app_id == app_key && window.title == account_name,
			"by the screen's app id and title");
		check(window.mode == WindowMode::fullscreen && window.box == moved_box,
			"fullscreen, with the box it was moved to");
	}
	std::string id = remote::read_session_id(account_id);
	std::optional<restore::SavedToplevel> kept = kept_window(id, window_name);
	check(kept.has_value(), "app-sessions.json holds the window named screen in the account's session");
	if (kept.has_value()) {
		check(kept->window.mode == WindowMode::fullscreen && kept->window.box == moved_box,
			"fullscreen, with the same box");
	}
	std::optional<remote::SessionState> state = state_of();
	check(state && state->state == remote::State::ended && state->reason == "The window was closed",
		"the program ended when the window was closed");
	check(notifications.count("NOTIFY") == 0, "and said nothing of it");
}

// ---- the first run, the Mac's windows one by one ----

bool mac_windows_are_open() {
	return std::ranges::all_of(mac_windows, [](const MacWindow &window) { return titled(title_of(window)) != nullptr; });
}

Result the_windows_open() {
	if (auto wait = wait_for(mac_windows_are_open() && settled() && state_is(remote::State::connected),
			{.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(mac_windows_are_open(), "each of the Mac's windows and its menu bar is a window");
	if (!mac_windows_are_open()) {
		return finish();
	}
	check(mac_view() == nullptr, "the screen is not a window while the windows are shown");
	for (MacWindow &window : mac_windows) {
		View *view = titled(title_of(window));
		check(std::string_view(view->shell_app_id()) == window.app_id,
			std::format("{} has its app's id in the account", window.title));
		window.opened = view->content_box();
	}
	check(remote::read_session_id(account_id).size() > 0, "the program kept the id of the account's session");
	return after(100);
}

Result the_windows_are_moved() {
	if (!mac_windows_are_open()) {
		return finish();
	}
	for (const MacWindow &window : mac_windows) {
		titled(title_of(window))->move(window.x, window.y);
	}
	return after(300);
}

bool windows_stand_where_moved() {
	return std::ranges::all_of(mac_windows, [](const MacWindow &window) {
		const View *view = titled(title_of(window));
		return view != nullptr && view->content_box().x == window.x && view->content_box().y == window.y;
	});
}

Result they_stand_where_they_were_moved() {
	if (!mac_windows_are_open()) {
		return finish();
	}
	if (auto wait = wait_for(windows_stand_where_moved() && settled())) {
		return *wait;
	}
	for (MacWindow &window : mac_windows) {
		window.box = titled(title_of(window))->content_box();
		check(window.box.x == window.x && window.box.y == window.y && !wlr_box_empty(&window.box),
			std::format("{} stands at the box it was moved to ({},{} {}x{})", window.title, window.box.x,
				window.box.y, window.box.width, window.box.height));
		check(!(window.box == window.opened), std::format("which is not where {} opened", window.title));
	}
	return after(100);
}

// What the Mac was told while the first run lasted: windows are never closed by a log out. The
// stand-in's log holds each close command bin/ssh ran and its state file each window it closed.
bool mac_closed_nothing() {
	const std::vector<MacEvent> events = mac_events(log_path);
	if (std::ranges::any_of(events, [](const MacEvent &event) { return event.kind == MacEvent::Kind::close; })) {
		return false;
	}
	JsonAnswer state(read_text(world_path + ".state"));
	JsonObject *object = state.object();
	JsonNode *closed = object != nullptr ? json_object_get_member(object, "closed") : nullptr;
	return closed == nullptr || !JSON_NODE_HOLDS_ARRAY(closed) || json_array_get_length(json_node_get_array(closed)) == 0;
}

// What the first run left: each window in both files, by its app id and its name, at its own box.
void check_the_windows_are_kept() {
	std::optional<restore::SavedSession> ended = ended_session();
	check(ended.has_value() && ended->windows.size() == std::size(mac_windows),
		std::format("session.json lists the Mac's windows ({})", ended ? ended->windows.size() : 0));
	const std::string id = remote::read_session_id(account_id);
	for (const MacWindow &window : mac_windows) {
		if (ended.has_value()) {
			const auto saved = std::ranges::find_if(ended->windows, [&window](const restore::SavedWindow &listed) {
				return listed.app_id == window.app_id && listed.title == window.title;
			});
			check(saved != ended->windows.end() && saved->mode == WindowMode::normal && saved->box == window.box,
				std::format("session.json has {} by its app id and title, at its box", window.title));
		}
		const std::optional<restore::SavedToplevel> kept = kept_window(id, window.name);
		check(kept.has_value() && kept->window.box == window.box,
			std::format("app-sessions.json names it {} in the account's session, at its box", window.name));
	}
	for (int i = 0; i < 100 && !state_is(remote::State::ended); i++) {
		usleep(50'000);
	}
	const std::optional<remote::SessionState> state = state_of();
	check(state && state->state == remote::State::ended && state->reason == "Disconnected",
		"the program disconnected with the session");
	check(mac_closed_nothing(), "and the Mac closed no window: a log out leaves them open");
}

// ---- the second run: a login with the shell running ----

// The shell's world: canvas.remote, the probe, and nothing else.
void write_shell_world() {
	std::string config_dir = std::string(std::getenv("XDG_CONFIG_HOME")) + "/wayland-canvas";
	mkdir_p(config_dir);
	std::string plugins_dir = std::string(std::getenv("WAYLAND_CANVAS_BIN"));
	plugins_dir = std::filesystem::path(plugins_dir).parent_path().parent_path().string() + "/plugins";
	std::vector<std::string> ids;
	for (const auto &entry : std::filesystem::directory_iterator(plugins_dir)) {
		std::string id = entry.path().filename().string();
		if (entry.is_directory() && id != "canvas.remote") {
			ids.push_back(id);
		}
	}
	std::ranges::sort(ids);
	std::string disabled;
	for (const std::string &id : ids) {
		disabled += std::format("{}\"{}\": {{\"enabled\": false}}", disabled.empty() ? "" : ", ", id);
	}
	// canvas.remote: windows one by one is gated by Experimental Features, off by default
	// (docs/intents/apps/remote-desktops.md, Accounts); this scenario is what tests it restores.
	write_file(config_dir + "/shell.json", std::format(
		"{{\"plugins\": {{\"canvas.remote\": {{\"settings\": {{\"experimental\": true}}}}, {}}}}}\n",
		disabled));
	if (off) {
		write_file(config_dir + "/canvas.conf", "[session]\nrestore = off\n");
	}
	std::string probe = std::string(std::getenv("XDG_DATA_HOME")) + "/wayland-canvas/plugins/canvas.probe";
	mkdir_p(probe);
	write_file(probe + "/plugin.json",
		"{\"id\": \"canvas.probe\", \"name\": \"Probe\", \"version\": \"1.0.0\", \"apiVersion\": 1,\n"
		" \"contributes\": {\"surfaces\": [{\"id\": \"probe\", \"entry\": \"Probe.qml\"}]}}\n");
	write_file(probe + "/Probe.qml",
		"import QtQuick\nimport Quickshell\nimport Quickshell.Io\n"
		"// The scenario's probe: writes the restore the compositor told the shell, once.\n"
		"Item {\n\tproperty var api: null\n"
		"\tFileView {\n\t\tid: out\n\t\tpath: Quickshell.env(\"CANVAS_PROBE_FILE\")\n"
		"\t\tblockWrites: true\n\t\tprintErrors: false\n\t}\n"
		"\tComponent.onCompleted: api.compositor.call(\"state\", undefined, function(state, error) {\n"
		"\t\tout.setText(error !== null ? \"error \" + error + \"\\n\"\n"
		"\t\t\t: JSON.stringify(state.restore) + \"\\n\")\n\t})\n}\n");
	probe_path = scratch() + "/probe.json";
	std::filesystem::remove(probe_path);
	setenv("CANVAS_PROBE_FILE", probe_path.c_str(), 1);
}

Result the_restore_is_reported() {
	act_when(true, [] {
		check(subscriber.start({std::getenv("WAYLAND_CANVAS_BIN"), "msg", "subscribe"}),
			"the events subscriber started");
		run_msg("state", "", "state-first");
	});
	if (auto wait = wait_for(command_done("state-first"))) {
		return *wait;
	}
	check(command_code("state-first") == 0, "`msg state` answered");
	Restore restore = restore_of_state(command_out("state-first"));
	check(restore.reported, "the state has a restore");
	if (off) {
		check(restore.reported && !restore.active && restore.waiting.empty(),
			"which is not active: a login with restore off waits for nothing");
		return after(100);
	}
	check(restore.active && waits_for_the_account(restore),
		std::format("it is active and waits for the account's window ({})", list_of(restore.waiting)));
	return after(100);
}

bool probe_written() {
	std::string text = read_text(probe_path);
	return !text.empty() && text.back() == '\n';
}

Result the_shell_saw_it() {
	if (auto wait = wait_for(probe_written(), {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(probe_written(), "the shell started and asked the compositor for its state");
	std::string text = read_text(probe_path);
	Restore restore = restore_of_probe(text);
	if (off) {
		check(restore.reported && !restore.active, std::format("it was told no restore lasts ({})", text));
		return after(100);
	}
	check(restore.active && waits_for_the_account(restore),
		std::format("it was told a restore waits for the account's window ({})", text));
	return after(100);
}

Result the_session_connects_by_itself() {
	if (auto wait = wait_for(state_is(remote::State::connected), {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	std::optional<remote::SessionState> state = state_of();
	check(state && state->state == remote::State::connected,
		std::format("the plugin connected the account: its state file says connected ({})",
			state ? state->reason : "no state file"));
	if (state) {
		program_pid = state->pid;
		check(remote::pid_alive(program_pid), "its program is running");
	}
	check(masters() == masters_before + 1, "through one ssh master: the account connected once");
	return after(100);
}

// The shell has asked and been told no restore lasts: a connect, had one been made, shows within
// this time.
Result the_shell_has_had_time() {
	return after(4000);
}

Result nothing_connected() {
	check(!state_of().has_value(), "no state file: no session was started");
	check(read_text(ssh_log_path) == ssh_before, "no ssh was run");
	check(!account_has_a_window(), "and no window of the Mac opened");
	check(count_of(subscriber.said(), "\"event\":\"restore\"") == 0, "the compositor told no restore event");
	check(!server->session_keeper.brought_back().has_value(), "nothing was brought back at login");
	return finish();
}

bool restore_over() {
	return !server->window_restore.active();
}

Result the_window_takes_its_place() {
	View *view = mac_view();
	if (auto wait = wait_for(view != nullptr && view->mode == WindowMode::fullscreen && restore_over()
			&& settled(), {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(view != nullptr, "the Mac's screen is a window");
	if (view == nullptr) {
		return finish();
	}
	check(std::string_view(view->shell_app_id()) == app_key, "of the account");
	check(view->mode == WindowMode::fullscreen, "it came back fullscreen");
	check(view->saved == moved_box, std::format("leaving fullscreen goes back to its saved box ({},{} {}x{})",
		view->saved.x, view->saved.y, view->saved.width, view->saved.height));
	Desktop *own = server->canvas.fullscreen_desktops.own_desktop(*view);
	check((own != nullptr) == had_own_desktop, "on a desktop of its own as it was, or in place as it was");
	const Desktop *area = own != nullptr ? own : server->canvas.desktop_of(*view);
	check(area != nullptr && view->content_box() == area->frame(), "and it fills its desktop");
	check(server->session_keeper.brought_back().has_value(), "the login brought back the session");
	return after(100);
}

Result the_restore_ends() {
	if (auto wait = wait_for(subscriber.said_line("{\"event\":\"restore\",\"params\":{\"active\":false}}"),
			{.budget_ms = 5000})) {
		return *wait;
	}
	check(subscriber.said_line("{\"event\":\"restore\",\"params\":{\"active\":false}}"),
		std::format("a restore event told the restore ended ({})", subscriber.since(0)));
	run_msg("state", "", "state-after");
	return after(300);
}

Result the_state_and_the_list() {
	if (auto wait = wait_for(command_done("state-after"))) {
		return *wait;
	}
	check(command_code("state-after") == 0, "`msg state` answered");
	Restore restore = restore_of_state(command_out("state-after"));
	check(restore.reported && !restore.active && restore.waiting.empty(),
		"the state says no restore lasts");
	std::vector<WindowRow> rows = window_rows(command_out("state-after"));
	check(rows.size() == 1, std::format("the window list has one window ({})", rows.size()));
	View *view = mac_view();
	if (rows.size() != 1 || view == nullptr) {
		return finish();
	}
	check(rows[0].title == account_name && rows[0].app_id == app_key,
		"the Mac's screen, by its title and the account's app id");
	check(rows[0].entry.empty(), "which no desktop entry names");
	Desktop *own = server->canvas.fullscreen_desktops.own_desktop(*view);
	const Desktop *area = own != nullptr ? own : server->canvas.desktop_of(*view);
	check(area != nullptr && rows[0].desktop == std::optional<long long>{static_cast<int>(area->id())},
		"on the desktop it fills");
	check(rows[0].focused, "with the focus it had");
	return after(100);
}

// ---- the second run, the Mac's windows one by one ----

Result the_windows_take_their_places() {
	if (auto wait = wait_for(mac_windows_are_open() && titled(photo_title) != nullptr && restore_over()
			&& settled(), {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(mac_windows_are_open(), "each of the Mac's windows and its menu bar is a window");
	check(mac_view() == nullptr, "and the screen is not");
	if (!mac_windows_are_open()) {
		return finish();
	}
	for (const MacWindow &window : mac_windows) {
		const View *view = titled(title_of(window));
		check(std::string_view(view->shell_app_id()) == window.app_id, std::format("{} is its app's", title_of(window)));
		const wlr_box box = view->content_box();
		check(view->mode == WindowMode::normal && box == window.box,
			std::format("{}, now titled {}, came back at its saved box ({},{} {}x{})", window.name,
				title_of(window), box.x, box.y, box.width, box.height));
	}
	const View *photo = titled(photo_title);
	check(photo != nullptr && std::string_view(photo->shell_app_id()) == photo_app_id,
		"the window the Mac opened since is a window of its app");
	if (photo != nullptr) {
		const wlr_box box = photo->content_box();
		const Rect shown = output().viewport();
		check(std::ranges::none_of(mac_windows, [&box](const MacWindow &window) { return box == window.box; }),
			"it took no saved box");
		check(std::abs(box.x + box.width / 2.0 - shown.cx()) < 2 && std::abs(box.y + box.height / 2.0 - shown.cy()) < 2,
			std::format("and opened as a new window does, centred in the viewport ({},{} {}x{})", box.x, box.y,
				box.width, box.height));
	}
	check(server->session_keeper.brought_back().has_value(), "the login brought back the session");
	return after(100);
}

Result the_state_and_the_windows() {
	if (auto wait = wait_for(command_done("state-after"))) {
		return *wait;
	}
	check(command_code("state-after") == 0, "`msg state` answered");
	Restore restore = restore_of_state(command_out("state-after"));
	check(restore.reported && !restore.active && restore.waiting.empty(),
		"the state says no restore lasts");
	std::vector<WindowRow> rows = window_rows(command_out("state-after"));
	check(rows.size() == std::size(mac_windows) + 1,
		std::format("the window list has the Mac's windows and the new one ({})", rows.size()));
	for (const MacWindow &window : mac_windows) {
		const auto row = std::ranges::find(rows, std::string(title_of(window)), &WindowRow::title);
		check(row != rows.end() && row->app_id == window.app_id && row->entry.empty(),
			std::format("{} is listed by its app id, which no desktop entry names", title_of(window)));
	}
	const auto row = std::ranges::find(rows, std::string(photo_title), &WindowRow::title);
	check(row != rows.end() && row->app_id == photo_app_id, "and so is the new window");
	return after(100);
}

Result the_screen_shows_the_mac() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	Desktop *own = server->canvas.fullscreen_desktops.own_desktop(*view);
	if (own != nullptr && output().desktop_showing() != own) {
		output().goto_desktop(*own);
		return after(300);
	}
	if (auto wait = shot_until("mac", mac_drawn)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("mac");
	check(screen.has_value() && mac_drawn(*screen),
		"the Mac's windows and backdrop are drawn, scaled to fit");
	return after(100);
}

Result it_leaves_fullscreen() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	view->set_fullscreen(false);
	return after(300);
}

Result it_goes_back_to_its_box() {
	View *view = mac_view();
	if (view == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(view->mode == WindowMode::normal && view->content_box() == moved_box
			&& settled(), {.budget_ms = 5000})) {
		return *wait;
	}
	check(view->mode == WindowMode::normal && view->content_box() == moved_box,
		std::format("leaving fullscreen puts it at its saved box ({},{} {}x{})", view->content_box().x,
			view->content_box().y, view->content_box().width, view->content_box().height));
	return after(100);
}

Result nothing_went_wrong() {
	check(notifications.count("NOTIFY") == 0, "the session raised no notification");
	check(masters() == masters_before + 1, "and the account is still on its one ssh master");
	kill(program_pid, SIGTERM);
	return after(200);
}

Result the_session_ends() {
	if (auto wait = wait_for(!remote::pid_alive(program_pid) && !account_has_a_window(),
			{.budget_ms = gone_budget_ms})) {
		return *wait;
	}
	std::optional<remote::SessionState> state = state_of();
	check(state && state->state == remote::State::ended && state->reason == "Disconnected",
		"Disconnect ended the session");
	ssh_after_login = read_text(ssh_log_path);
	return after(100);
}

// ---- a shell that starts after the restore ended ----

// The shell reloads for an edit of its config: its parts are made again, the reconnect among
// them, and the probe writes what the compositor tells it now.
Result the_shell_reloads() {
	std::filesystem::remove(probe_path);
	std::string path = std::string(std::getenv("XDG_CONFIG_HOME")) + "/wayland-canvas/shell.json";
	write_file(path, read_text(path) + "\n");
	return after(300);
}

Result the_reloaded_shell_asks() {
	if (auto wait = wait_for(probe_written(), {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(probe_written(), "the shell reloaded and asked the compositor for its state again");
	Restore restore = restore_of_probe(read_text(probe_path));
	check(restore.reported && !restore.active, "it was told no restore lasts");
	return after(100);
}

Result it_connects_nothing() {
	std::optional<remote::SessionState> state = state_of();
	check(state && state->state == remote::State::ended && state->reason == "Disconnected",
		"the account's state is still the one Disconnect left");
	check(read_text(ssh_log_path) == ssh_after_login, "no ssh was run");
	check(!account_has_a_window(), "and no window of the Mac opened");
	return finish();
}

// ---- what is left ----

// The processes of this run other than this one: those that carry its runtime directory.
std::vector<pid_t> processes_of_the_run() {
	const std::string want = "XDG_RUNTIME_DIR=" + runtime_path;
	std::vector<pid_t> found;
	std::error_code ec;
	for (std::filesystem::directory_iterator each("/proc", ec), end; !ec && each != end; each.increment(ec)) {
		std::string name = each->path().filename().string();
		if (name.empty() || !std::isdigit(static_cast<unsigned char>(name[0]))) {
			continue;
		}
		pid_t pid = static_cast<pid_t>(std::atoi(name.c_str()));
		if (pid == getpid()) {
			continue;
		}
		std::string environment = read_text("/proc/" + name + "/environ");
		for (std::size_t at = environment.find(want); at != std::string::npos;
				at = environment.find(want, at + 1)) {
			bool starts = at == 0 || environment[at - 1] == '\0';
			bool ends = at + want.size() < environment.size() && environment[at + want.size()] == '\0';
			if (starts && ends) {
				found.push_back(pid);
				break;
			}
		}
	}
	return found;
}

// Nothing of the run stays up once the compositor is gone: the shell goes with its display and
// the program with its window. What does not is killed, and said.
void check_nothing_is_left() {
	std::vector<pid_t> left;
	for (int i = 0; i < 100; i++) {
		left = processes_of_the_run();
		if (left.empty()) {
			break;
		}
		usleep(100'000);
	}
	check(left.empty(), std::format("nothing of the run is left running ({} processes)", left.size()));
	for (pid_t pid : left) {
		kill(pid, SIGKILL);
	}
}

} // namespace

int main(int argc, char **argv) {
	std::string variant = argc > 1 ? argv[1] : "login";
	if (variant != "login" && variant != "off" && variant != "windows") {
		std::fprintf(stderr, "remoterestore: no variant %s\n", variant.c_str());
		return 2;
	}
	off = variant == "off";
	one_by_one = variant == "windows";
	if (!begin(off ? "remoterestore-off" : one_by_one ? "remoterestore-windows" : "remoterestore",
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_STANDIN_PYTHON", "CANVAS_MAC_STANDIN",
				"CANVAS_SECRETS_STANDIN", "CANVAS_NOTIFICATIONS_STANDIN", "CANVAS_SSH_STANDIN"})) {
		return 2;
	}
	python_command = std::getenv("CANVAS_STANDIN_PYTHON");
	mac_command = std::getenv("CANVAS_MAC_STANDIN");
	std::string run_variant = off ? "off" : one_by_one ? "windows" : "in";
	// Before the server starts: it reads the files and the choice at start-up.
	scratch_env("XDG_DATA_HOME", "xdg-data");

	// The first run: the account connects, and the session logs out.
	if (!start_standins(run_variant)) {
		stop_private_buses();
		return 2;
	}
	Options first;
	first.start_bar = false; // no shell yet: the program is started by hand
	first.own_session_files = true;
	std::vector<Step> first_steps = {{"devices and the session", devices_and_the_session}};
	if (one_by_one) {
		first_steps.insert(first_steps.end(), {
			{"the windows open", the_windows_open},
			{"the windows are moved", the_windows_are_moved},
			{"they stand where they were moved", they_stand_where_they_were_moved},
			{"the session logs out", the_session_logs_out},
		});
	} else {
		first_steps.insert(first_steps.end(), {
			{"the screen opens fullscreen", the_screen_opens_fullscreen},
			{"the window leaves fullscreen", the_window_leaves_fullscreen},
			{"the window is moved", the_window_is_moved},
			{"the window goes fullscreen again", the_window_goes_fullscreen_again},
			{"it is fullscreen with its box", it_is_fullscreen_with_its_box},
			{"the session logs out", the_session_logs_out},
		});
	}
	int status = run(first, std::move(first_steps));
	stop_private_buses();
	if (status == 2) {
		return 2;
	}
	if (one_by_one) {
		check_the_windows_are_kept();
	} else {
		check_the_logout();
	}
	if (failures() != 0) {
		return 1;
	}
	ssh_before = read_text(ssh_log_path);
	masters_before = masters();
	// The Mac has opened a window since.
	if (one_by_one) {
		login_again = true;
		write_world();
	}

	// The second run: the next login, with the shell.
	if (!start_standins(run_variant)) {
		stop_private_buses();
		return 2;
	}
	write_shell_world();
	Options second;
	second.own_session_files = true;
	std::vector<Step> steps = {
		{"the restore is reported", the_restore_is_reported},
		{"the shell saw it", the_shell_saw_it},
	};
	if (off) {
		steps.insert(steps.end(), {
			{"the shell has had time", the_shell_has_had_time},
			{"nothing connected", nothing_connected},
		});
	} else if (one_by_one) {
		steps.insert(steps.end(), {
			{"the session connects by itself", the_session_connects_by_itself},
			{"the windows take their places", the_windows_take_their_places},
			{"the restore ends", the_restore_ends},
			{"the state and the list", the_state_and_the_windows},
			{"nothing went wrong", nothing_went_wrong},
			{"the session ends", the_session_ends},
			{"the shell reloads", the_shell_reloads},
			{"the reloaded shell asks", the_reloaded_shell_asks},
			{"the shell has had time", the_shell_has_had_time},
			{"it connects nothing", it_connects_nothing},
		});
	} else {
		steps.insert(steps.end(), {
			{"the session connects by itself", the_session_connects_by_itself},
			{"the window takes its place", the_window_takes_its_place},
			{"the restore ends", the_restore_ends},
			{"the state and the window list", the_state_and_the_list},
			{"the screen shows the Mac", the_screen_shows_the_mac},
			{"it leaves fullscreen", it_leaves_fullscreen},
			{"it goes back to its box", it_goes_back_to_its_box},
			{"nothing went wrong", nothing_went_wrong},
			{"the session ends", the_session_ends},
			{"the shell reloads", the_shell_reloads},
			{"the reloaded shell asks", the_reloaded_shell_asks},
			{"the shell has had time", the_shell_has_had_time},
			{"it connects nothing", it_connects_nothing},
		});
	}
	status = run(second, std::move(steps));
	stop_private_buses();
	check_nothing_is_left();
	return status != 0 || failures() != 0 ? 1 : 0;
}
