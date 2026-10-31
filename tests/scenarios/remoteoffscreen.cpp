// End-to-end scenario for a Mac's windows that leave its screen
// (src/remote/off_screen_windows.cpp): the real wayland-canvas-remote against the real compositor
// and the stand-in Mac (remote-standins/mac.py and bin/ssh), with a stand-in Secret Service and a
// stand-in notification server on private buses. Run as the test 'remotewindows-offscreen'.
//
// A window the Mac minimizes is minimized here and keeps the last picture it had. Restoring it
// here asks the Mac to restore it and raise it, and shows it. A window that goes off the Mac's
// screen and comes back by itself is shown here again with nothing asked of the Mac, unless a local
// client has the keyboard: it asks for activation in the name of the session's window that has the
// keyboard, so with none it asks for none and the client keeps the keyboard. The windows of an app
// that is hidden behave the same, one by one. A restore the Mac refuses minimizes the window again,
// and a hidden window the Mac closes closes here. Closing a minimized window here closes it on the
// Mac.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core/process.h"
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "remote/state_file.h"
#include "render/capture.h"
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
	std::string color;
	bool minimized = false;
};

struct World {
	// Whether the Mac lets the session's commands change its windows
	bool accessibility = true;
	std::vector<MacWindow> windows;
} world;

constexpr uint32_t documents_color = 0x3366cc, notes_color = 0xcc6633, photo_color = 0x8844aa,
	slides_color = 0x33aa55;
constexpr int documents_id = 101, todo_id = 102, photo_id = 103, slides_id = 104;
constexpr int finder_pid = 400, notes_pid = 401, preview_pid = 402;

void reset_world() {
	world = World{};
	world.windows = {
		{documents_id, "Finder", "com.apple.finder", finder_pid, "Documents", 100, 80, 300, 200, "#3366cc"},
		{todo_id, "Notes", "com.apple.Notes", notes_pid, "Todo", 450, 250, 200, 150, "#cc6633"},
		{photo_id, "Preview", "com.apple.Preview", preview_pid, "Photo", 20, 300, 120, 100, "#8844aa"},
		{slides_id, "Preview", "com.apple.Preview", preview_pid, "Slides", 160, 300, 120, 100, "#33aa55"},
	};
}

Child secrets, notifications, mac, session;
pid_t session_group = -1;
std::string world_path, log_path, runtime_path, run_script;

MacWindow &mac_window(int id) {
	return *std::ranges::find(world.windows, id, &MacWindow::id);
}

void write_world() {
	std::string windows;
	for (const MacWindow &window : world.windows) {
		windows += std::format(R"({}{{"id": {}, "app": "{}", "bundle": "{}", "pid": {}, "title": "{}", "x": {}, "y": {}, )"
			R"("width": {}, "height": {}, "layer": 0, "color": "{}", "minimized": {}}})",
			windows.empty() ? "" : ", ", window.id, window.app, window.bundle, window.pid, window.title, window.x,
			window.y, window.width, window.height, window.color, window.minimized);
	}
	const std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "screen": {{"width": {}, "height": {}, "scale": 1}}, )"
		R"("windows": [{}], "ssh": {{"accessibility": {}, "list-lag": 0.2}}}})",
		password, mac_w, mac_h, windows, world.accessibility);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

// ---- the session and what it asked of the Mac ----

std::optional<remote::SessionState> state_of() {
	return remote::parse_state(read_text(remote::state_path(runtime_path + "/wayland-canvas-remote", account)));
}

bool connected() {
	std::optional<remote::SessionState> state = state_of();
	return state && state->state == remote::State::connected;
}

bool group_gone() {
	return kill(-session_group, 0) != 0 && errno == ESRCH;
}

int mac_port() {
	return std::atoi(read_text(world_path + ".port").c_str());
}

// The commands the Mac's world was asked, as the stand-in logged them, in order.
std::string asked() {
	return read_text(log_path);
}

std::string entry(std::string_view type, int pid, int window, bool ok = true) {
	return std::format(R"({{"type": "{}", "pid": {}, "window": {}, "ok": {}}})", type, pid, window,
		ok ? "true" : "false");
}

int asked_times(const std::string &line) {
	return count_of(asked(), line);
}

bool asked_of(int window) {
	return count_of(asked(), std::format(R"("window": {},)", window)) > 0;
}

// What the Mac was asked of one window, `unminimize` before `raise` as the Mac's script does.
bool restored_on_mac(int pid, int window) {
	const std::string log = asked();
	const size_t un = log.find(entry("unminimize", pid, window)), raise = log.find(entry("raise", pid, window));
	return un != std::string::npos && raise != std::string::npos && un < raise;
}

// ---- the windows ----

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

uint32_t rgb(const Image &image, int x, int y) {
	if (x < 0 || y < 0 || x >= image.width() || y >= image.height()) {
		return 0xdeadbeef;
	}
	return image.pixel(x, y) & 0xffffff;
}

// How many of the probes of the picture the stand-in drew (remote-standins/README.md, The picture)
// the window's own capture gets wrong: the body either side of the stripe, and the checker's squares.
int wrong_probes(View &view, uint32_t color) {
	CairoSurfacePtr captured = capture_view(view, 1.0f);
	if (captured == nullptr) {
		return 99;
	}
	const Image image = Image::of(captured.get());
	const int border = 2, title = 20, square = 2;
	const int body_width = image.width() - 2 * border, body_height = image.height() - 2 * border - title;
	const int stripe_x = border + body_width / 4, stripe_y = border + title;
	const int luminance = static_cast<int>((299 * (color >> 16 & 0xff) + 587 * (color >> 8 & 0xff) + 114 * (color & 0xff)) / 1000);
	const uint32_t ink = luminance < 128 ? 0xffffff : 0x000000;
	struct Probe {
		int x, y;
		uint32_t expected;
	};
	const Probe probes[] = {
		{border + body_width / 8, stripe_y + body_height / 2, color},
		{stripe_x + 8 + 10, stripe_y + body_height / 2, color},
		{stripe_x, stripe_y, ink}, {stripe_x + square, stripe_y, color},
		{stripe_x, stripe_y + square, color}, {stripe_x + square, stripe_y + square, ink},
	};
	int wrong = 0;
	for (const Probe &probe : probes) {
		wrong += rgb(image, probe.x, probe.y) != probe.expected;
	}
	return wrong;
}

View *documents = nullptr, *todo = nullptr, *photo = nullptr, *slides = nullptr;

bool minimized(const View *view) {
	return view != nullptr && view->minimized;
}

bool shown(const View *view) {
	return view != nullptr && view->mapped && !view->minimized;
}

// ---- the steps ----

Result devices() {
	attach_pointer();
	attach_keyboard();
	return after(200);
}

Result session_starts() {
	write_world();
	setenv("CANVAS_CONNECT_REDIRECT", std::format("{}:5900=127.0.0.1:{}", address, mac_port()).c_str(), 1);
	session.start({run_script, account}, {.own_group = true});
	session_group = session.pid();
	return after(300);
}

Result windows_open() {
	if (auto wait = wait_for(titled("Documents") != nullptr && titled("Todo") != nullptr && titled("Photo") != nullptr
			&& titled("Slides") != nullptr && connected() && settled(), {.budget_ms = 20000})) {
		return *wait;
	}
	documents = titled("Documents");
	todo = titled("Todo");
	photo = titled("Photo");
	slides = titled("Slides");
	check(documents != nullptr && todo != nullptr && photo != nullptr && slides != nullptr,
		"each of the Mac's windows is a window here");
	if (documents == nullptr || todo == nullptr || photo == nullptr || slides == nullptr) {
		return finish();
	}
	check(windows_of().size() == 4, "and nothing else is");
	check(shown(documents) && shown(todo) && shown(photo) && shown(slides), "none of them is minimized");
	return after(200);
}

Result windows_are_drawn() {
	if (auto wait = wait_for(wrong_probes(*documents, documents_color) == 0 && wrong_probes(*todo, notes_color) == 0
			&& wrong_probes(*photo, photo_color) == 0 && wrong_probes(*slides, slides_color) == 0)) {
		return *wait;
	}
	check(true, "each shows its own picture");
	check(asked().empty(), "and nothing has been asked of the Mac");
	return after(100);
}

// ---- a window minimized on the Mac ----

Result a_window_is_minimized_on_the_mac() {
	mac_window(documents_id).minimized = true;
	write_world();
	return after(300);
}

Result it_is_minimized_here() {
	if (auto wait = wait_for(minimized(documents) && settled())) {
		return *wait;
	}
	check(titled("Documents") == documents && windows_of().size() == 4, "the window stays a window here");
	check(minimized(documents), "minimized");
	check(shown(todo) && shown(photo) && shown(slides), "the others are not");
	return after(800);
}

Result it_keeps_its_last_picture() {
	check(wrong_probes(*documents, documents_color) == 0,
		"the minimized window still has the picture it last showed, though the Mac's screen shows none of it");
	check(asked().empty(), "and nothing was asked of the Mac");
	return after(100);
}

// ---- restored here ----

Result the_window_is_restored_here() {
	documents->activate();
	return after(300);
}

Result the_mac_restores_it() {
	if (auto wait = wait_for(restored_on_mac(finder_pid, documents_id))) {
		return *wait;
	}
	check(true, "the Mac is asked to restore the window, and then to raise it");
	check(shown(documents), "and it is shown here");
	return after(1500);
}

Result it_stays_shown() {
	check(shown(documents), "it stays shown once the Mac lists it on its screen");
	check(asked_times(entry("unminimize", finder_pid, documents_id)) == 1
			&& asked_times(entry("raise", finder_pid, documents_id)) == 1,
		"and the Mac was asked once");
	check(wrong_probes(*documents, documents_color) == 0, "with its picture");
	return after(100);
}

// ---- off the screen and back by itself ----

Result a_window_goes_off_the_mac() {
	mac_window(todo_id).minimized = true;
	write_world();
	return after(300);
}

Result it_is_minimized_too() {
	if (auto wait = wait_for(minimized(todo) && settled())) {
		return *wait;
	}
	check(minimized(todo), "a window that goes off the Mac's screen by itself is minimized here");
	return after(100);
}

Result the_window_comes_back_on_the_mac() {
	mac_window(todo_id).minimized = false;
	write_world();
	return after(300);
}

Result it_is_shown_again_here() {
	if (auto wait = wait_for(shown(todo) && settled())) {
		return *wait;
	}
	check(shown(todo), "and shown again here when it is back on the Mac's screen");
	check(!asked_of(todo_id), "with nothing asked of the Mac");
	check(wrong_probes(*todo, notes_color) == 0, "and its picture is the Mac's");
	return after(1500);
}

Result it_stays_shown_again() {
	check(shown(todo), "it stays shown");
	return after(100);
}

// ---- back by itself while another client has the keyboard ----

View *local = nullptr;

Result a_local_client_has_the_keyboard() {
	spawn("foot -T local sh -c 'exec sleep 600'");
	return after(500);
}

Result the_local_client_is_focused() {
	if (auto wait = wait_for(titled("local") != nullptr && settled())) {
		return *wait;
	}
	local = titled("local");
	check(local != nullptr, "a window of a local client is open");
	if (local == nullptr) {
		return finish();
	}
	server->focus.focus_view(local);
	return after(300);
}

Result a_window_goes_off_the_mac_again() {
	check(server->focus.focused_view() == local, "the local client has the keyboard");
	mac_window(todo_id).minimized = true;
	write_world();
	return after(300);
}

Result it_is_minimized_again_here() {
	if (auto wait = wait_for(minimized(todo) && settled())) {
		return *wait;
	}
	check(minimized(todo), "it is minimized here");
	check(server->focus.focused_view() == local, "and the local client keeps the keyboard");
	return after(100);
}

Result the_window_is_back_on_the_mac_again() {
	mac_window(todo_id).minimized = false;
	write_world();
	return after(1500);
}

Result the_local_client_keeps_the_keyboard() {
	check(server->focus.focused_view() == local, "the window that came back did not take the keyboard");
	check(minimized(todo), "and stays minimized here, for nothing activates it");
	check(!asked_of(todo_id), "with nothing asked of the Mac");
	return after(100);
}

Result the_window_is_restored_by_hand() {
	todo->activate();
	return after(300);
}

Result it_is_shown_by_hand() {
	if (auto wait = wait_for(shown(todo) && settled())) {
		return *wait;
	}
	check(shown(todo), "restored here, it is shown");
	check(!asked_of(todo_id), "and the Mac is asked nothing, for it is on its screen");
	return after(100);
}

// ---- an app that is hidden ----

Result an_app_is_hidden_on_the_mac() {
	mac_window(photo_id).minimized = true;
	mac_window(slides_id).minimized = true;
	write_world();
	return after(300);
}

Result its_windows_are_minimized_here() {
	if (auto wait = wait_for(minimized(photo) && minimized(slides) && settled())) {
		return *wait;
	}
	check(minimized(photo) && minimized(slides), "the windows of a hidden app are each minimized here");
	check(shown(documents) && shown(todo), "and the windows of other apps are not");
	check(wrong_probes(*photo, photo_color) == 0 && wrong_probes(*slides, slides_color) == 0,
		"each keeps its last picture");
	return after(100);
}

Result one_of_them_is_restored_here() {
	photo->activate();
	return after(300);
}

Result the_mac_restores_that_window() {
	if (auto wait = wait_for(restored_on_mac(preview_pid, photo_id))) {
		return *wait;
	}
	check(true, "the Mac is asked to restore that window");
	return after(1500);
}

Result only_that_window_is_shown() {
	check(shown(photo), "it is shown here");
	check(minimized(slides), "and the app's other window stays minimized");
	check(!asked_of(slides_id), "with nothing asked of the Mac for it");
	return after(100);
}

// ---- a restore the Mac refuses ----

Result the_mac_refuses() {
	world.accessibility = false;
	write_world();
	return after(300);
}

Result a_window_is_restored_here_in_vain() {
	slides->activate();
	check(shown(slides), "the window is shown here the moment it is restored");
	return after(300);
}

Result it_is_minimized_again() {
	if (auto wait = wait_for(asked_times(entry("raise", preview_pid, slides_id, false)) == 1 && minimized(slides))) {
		return *wait;
	}
	check(minimized(slides), "a restore the Mac refused minimizes the window again");
	check(asked_times(entry("unminimize", preview_pid, slides_id)) == 0, "the Mac did not restore it");
	return after(1500);
}

Result it_stays_minimized() {
	check(minimized(slides), "and it stays minimized");
	return after(100);
}

// ---- a hidden window the Mac closes ----

Result the_mac_closes_it() {
	std::erase_if(world.windows, [](const MacWindow &window) { return window.id == slides_id; });
	write_world();
	return after(300);
}

Result it_closes_here() {
	if (auto wait = wait_for(titled("Slides") == nullptr && windows_of().size() == 3)) {
		return *wait;
	}
	check(titled("Slides") == nullptr, "a minimized window the Mac closes closes here");
	check(titled("Documents") == documents && titled("Photo") == photo, "and the others stay");
	return after(100);
}

// ---- a minimized window closed here ----

int notified_before = 0;

Result a_window_is_minimized_again() {
	world.accessibility = true;
	mac_window(todo_id).minimized = true;
	write_world();
	return after(300);
}

Result it_is_minimized_here_again() {
	if (auto wait = wait_for(minimized(todo) && settled())) {
		return *wait;
	}
	check(minimized(todo), "the window is minimized here");
	return after(100);
}

Result the_minimized_window_is_closed() {
	notified_before = notifications.count("NOTIFY");
	todo->close();
	return after(300);
}

Result the_mac_closes_it_for_us() {
	if (auto wait = wait_for(titled("Todo") == nullptr && windows_of().size() == 2 && settled())) {
		return *wait;
	}
	check(asked_times(entry("close", notes_pid, todo_id)) == 1,
		"closing a window off the Mac's screen asks the Mac to close it, once, and it does");
	check(titled("Todo") == nullptr && titled("Documents") == documents && titled("Photo") == photo,
		"the window closes here and the others stay");
	check(notifications.count("NOTIFY") == notified_before, "and nobody is told of a refusal");
	return after(100);
}

Result disconnect() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

Result disconnected() {
	if (auto wait = wait_for(!session.running() && windows_of().empty() && settled())) {
		return *wait;
	}
	std::optional<remote::SessionState> state = state_of();
	check(state && state->state == remote::State::ended && state->reason == "Disconnected", "the session ended");
	check(group_gone(), "and no process of it is left");
	return finish();
}

bool start_standins() {
	const char *python = std::getenv("CANVAS_STANDIN_PYTHON");
	runtime_path = tmp_root() + "/rwo";
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	if (!start_private_buses(tmp_root() + "/sb-rwo")) {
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
		std::fprintf(stderr, "remoteoffscreen: a stand-in service did not start\n");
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
		std::fprintf(stderr, "remoteoffscreen: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

} // namespace

int main() {
	if (!begin("remoteoffscreen",
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_STANDIN_PYTHON", "CANVAS_MAC_STANDIN",
				"CANVAS_SECRETS_STANDIN", "CANVAS_NOTIFICATIONS_STANDIN", "CANVAS_SSH_STANDIN",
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
		{"a window is minimized on the Mac", a_window_is_minimized_on_the_mac},
		{"it is minimized here", it_is_minimized_here},
		{"it keeps its last picture", it_keeps_its_last_picture},
		{"the window is restored here", the_window_is_restored_here},
		{"the Mac restores it", the_mac_restores_it},
		{"it stays shown", it_stays_shown},
		{"a window goes off the Mac", a_window_goes_off_the_mac},
		{"it is minimized too", it_is_minimized_too},
		{"the window comes back on the Mac", the_window_comes_back_on_the_mac},
		{"it is shown again here", it_is_shown_again_here},
		{"it stays shown again", it_stays_shown_again},
		{"a local client has the keyboard", a_local_client_has_the_keyboard},
		{"the local client is focused", the_local_client_is_focused},
		{"a window goes off the Mac again", a_window_goes_off_the_mac_again},
		{"it is minimized again here", it_is_minimized_again_here},
		{"the window is back on the Mac again", the_window_is_back_on_the_mac_again},
		{"the local client keeps the keyboard", the_local_client_keeps_the_keyboard},
		{"the window is restored by hand", the_window_is_restored_by_hand},
		{"it is shown by hand", it_is_shown_by_hand},
		{"an app is hidden on the Mac", an_app_is_hidden_on_the_mac},
		{"its windows are minimized here", its_windows_are_minimized_here},
		{"one of them is restored here", one_of_them_is_restored_here},
		{"the Mac restores that window", the_mac_restores_that_window},
		{"only that window is shown", only_that_window_is_shown},
		{"the Mac refuses", the_mac_refuses},
		{"a window is restored here in vain", a_window_is_restored_here_in_vain},
		{"it is minimized again", it_is_minimized_again},
		{"it stays minimized", it_stays_minimized},
		{"the Mac closes it", the_mac_closes_it},
		{"it closes here", it_closes_here},
		{"a window is minimized again", a_window_is_minimized_again},
		{"it is minimized here again", it_is_minimized_here_again},
		{"the minimized window is closed", the_minimized_window_is_closed},
		{"the Mac closes it for us", the_mac_closes_it_for_us},
		{"disconnect", disconnect},
		{"disconnected", disconnected},
	};
	const int status = run(options, std::move(steps));
	stop_private_buses();
	return status;
}
