// End-to-end scenario for the remote session program (src/remote/main.cpp): the real
// wayland-canvas-remote against the real compositor, a stand-in Mac (remote-standins/mac.py and
// bin/ssh), a stand-in Secret Service and a stand-in notification server on private buses.
//
// Run without an argument, the Mac's screen is one window: opened fullscreen on a desktop of its
// own beside a window already there, drawn scaled to the output keeping its shape, a click and
// typed keys reaching the Mac at the right point as the right keysyms, Super+V as Command+V, the
// clipboard moving both ways through the Mac's pasteboard, Disconnect ending the session as
// "Disconnected" with nothing left running, and the window closed by the user ending it too.
//
// Run with `failures`, each way a session fails says why in its state file and in a
// notification, and leaves no process behind: a refused login, an address that does not answer,
// Remote Login refused, Remote Login refused with a last line that is hostile text, a password the
// keyring lacks, this machine's own address, a connection that drops and a compositor that goes.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "canvas/desktop.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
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
// The Mac's screen, in pixels at scale 1. On the 1280 x 720 output it is drawn 1152 x 720 (a
// factor of 1.44), between two black bars of 64.
constexpr int mac_w = 800, mac_h = 500;
constexpr double zoom = 1.44;
constexpr int bar = 64;
constexpr uint32_t window_a = 0x3366cc, window_b = 0xcc6633, backdrop = 0x20303f;
constexpr const char *windows_json = R"([
	{"id": 101, "app": "Finder", "pid": 400, "title": "Documents", "x": 100, "y": 80, "width": 300, "height": 200, "layer": 0, "color": "#3366cc"},
	{"id": 102, "app": "Notes", "pid": 401, "title": "Todo", "x": 450, "y": 250, "width": 200, "height": 150, "layer": 0, "color": "#cc6633"}])";

struct Account {
	const char *id, *name, *address, *windows;
	bool has_password;
};
constexpr Account accounts[] = {
	{"mac-mini", "Mac mini", address, "one-screen", true},
	{"studio", "Studio", address, "one-screen", true},
	{"refused", "Refused Mac", address, "one-screen", true},
	{"silent", "Silent Mac", address, "one-screen", true},
	{"sshrefused", "Locked Mac", address, "one-screen", true},
	{"banner", "Banner Mac", address, "one-screen", true},
	{"nopassword", "Nameless Mac", address, "one-screen", false},
	{"loopback", "Loopback Mac", "127.0.0.1", "one-screen", true},
	{"localhost", "Localhost Mac", "localhost", "one-screen", true},
	{"dropped", "Dropped Mac", address, "one-screen", true},
	{"gone", "Gone Mac", address, "one-screen", true},
};

Child secrets, notifications, mac, session;
pid_t session_group = -1;
std::string world_path, log_path, ssh_log_path, runtime_path;
std::string mac_command, python_command;
int notified_before = 0;
std::size_t inputs_before = 0;
std::size_t desktops_before = 0;

struct World {
	bool refuse_login = false, ssh_refuse = false, drop = false;
	// What bin/ssh ends with on stderr when it fails, as JSON text: null is its own words
	std::string ssh_error_line = "null";
	// The Mac's main display's scale, which the session draws the screen at
	int scale = 1;
	std::string pasteboard = "text from before";
	std::optional<std::string> cut_text;
} world;

void write_world() {
	std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "refuse-login": {}, "screen": {{"width": {}, "height": {}, "scale": {}}}, )"
		R"("windows": {}, "pasteboard": "{}", "cut-text": {}, "drop": {}, "ssh": {{"refuse": {}, "error-line": {}}}}})",
		password, world.refuse_login, mac_w, mac_h, world.scale, windows_json, world.pasteboard,
		world.cut_text ? std::format("\"{}\"", *world.cut_text) : "null", world.drop, world.ssh_refuse,
		world.ssh_error_line);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

// The Mac's input, as mac.py logged it: how many events there are now.
std::size_t mac_inputs() {
	return mac_events(log_path).size();
}

// Whether the keys logged after `from` hold `run` one right after the other.
bool keys_hold(std::size_t from, const KeyRun &run) {
	return harness::keys_hold(mac_events(log_path), from, run);
}

// Whether the pointer was logged after `from` at (x, y), give or take a pixel, with `buttons`.
bool pointer_was(std::size_t from, int x, int y, int buttons) {
	return harness::pointer_was(mac_events(log_path), from, x, y, buttons);
}

// Whether the pointer was logged after `from` at (x, y) with `held`, and let go there after it.
bool pointer_then(std::size_t from, int x, int y, int held, int then) {
	return harness::pointer_then(mac_events(log_path), from, x, y, held, then);
}

// The output point where the Mac's pixel (x, y) is drawn.
Point on_output(double x, double y) {
	return Point{bar + x * zoom, y * zoom};
}

uint32_t rgb(const Image &screen, Point at) {
	return screen.pixel(static_cast<int>(std::lround(at.x)), static_cast<int>(std::lround(at.y))) & 0xffffff;
}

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

void start_session(const char *id) {
	notified_before = notifications.count("NOTIFY");
	session.start({std::getenv("CANVAS_REMOTE_SESSION"), "connect", id}, {.own_group = true});
	session_group = session.pid();
}

const Account &account_of(std::string_view id) {
	for (const Account &account : accounts) {
		if (id == account.id) {
			return account;
		}
	}
	return accounts[0];
}

// The text a session ended with, and what it leaves: nothing running, no ssh control socket,
// and a notification when it failed and none when the user ended it.
void check_ended(std::string_view id, std::string_view reason, bool failure, bool prefix = false) {
	std::optional<remote::SessionState> state = state_of(id);
	check(state && state->state == remote::State::ended, std::format("{}: the state file says ended", id));
	if (state) {
		bool same = prefix ? std::string_view(state->reason).starts_with(reason) : state->reason == reason;
		check(same, std::format("{}: it says \"{}\" (got \"{}\")", id, reason, state->reason));
	}
	check(group_gone(), std::format("{}: no process of the session is left", id));
	check(!control_left(), std::format("{}: and no ssh control socket", id));
	int notes = notifications.count("NOTIFY") - notified_before;
	check(notes == (failure ? 1 : 0), std::format("{}: {} notification(s) ({})", id, notes,
		notifications.since(0)));
	if (failure && state) {
		std::string line = std::format("NOTIFY wayland-canvas-remote | {} | {}", account_of(id).name,
			state->reason);
		check(notifications.said_line(line), std::format("{}: the notification carries the same sentence", id));
	}
}

// ---- the screen as one window ----

View *mac_view() {
	return titled("Mac mini");
}

// The buffer scale the picture is drawn at. The picture is a subsurface of the window's own
// surface, which holds a one pixel bar colour at scale 1, so the highest of the tree is the picture's.
int picture_scale(View &view) {
	int scale = 0;
	wlr_surface_for_each_surface(view.surface(), [](wlr_surface *surface, int, int, void *data) {
		int &highest = *static_cast<int *>(data);
		highest = std::max(highest, surface->current.scale);
	}, &scale);
	return scale;
}

Result devices_and_a_window() {
	attach_pointer();
	attach_keyboard();
	desktops_before = server->canvas.desktops.size();
	spawn("foot -T other sh -c 'exec sleep 600'");
	own_selection_text("text from here");
	return after(500);
}

Result other_window_maps() {
	if (auto wait = wait_for(titled("other") != nullptr && settled())) {
		return *wait;
	}
	check(titled("other") != nullptr, "a window is open on the desktop first");
	start_session("mac-mini");
	return after(100);
}

Result session_writes_state() {
	if (auto wait = wait_for(state_of("mac-mini").has_value())) {
		return *wait;
	}
	check(state_is("mac-mini", remote::State::connecting) || state_is("mac-mini", remote::State::connected),
		"the session starts and writes its state file");
	return after(300);
}

Result screen_opens_fullscreen() {
	View *view = mac_view();
	if (auto wait = wait_for(view != nullptr && view->mode == WindowMode::fullscreen
			&& server->canvas.fullscreen_desktops.own_desktop(*view) != nullptr && settled()
			&& state_is("mac-mini", remote::State::connected))) {
		return *wait;
	}
	check(view != nullptr, "the Mac's screen is a window");
	if (view == nullptr) {
		return finish();
	}
	check(std::string_view(view->shell_app_id()) == "wayland-canvas-remote.mac-mini",
		"its app id is wayland-canvas-remote.mac-mini");
	check(std::string_view(view->shell_title()) == "Mac mini", "its title is the account's name");
	check(picture_scale(*view) == 1, "drawn at scale 1, the Mac's main display's");
	check(view->mode == WindowMode::fullscreen, "it opened fullscreen");
	Desktop *own = server->canvas.fullscreen_desktops.own_desktop(*view);
	check(own != nullptr && server->canvas.desktops.size() == desktops_before + 1,
		"on a desktop of its own, as another window stands on the first");
	check(own != nullptr && output().desktop_showing() == own, "which the screen shows");
	View *other = titled("other");
	check(other != nullptr && own != nullptr && !own->contains(other->frame_rect().cx(), other->frame_rect().cy()),
		"and the other window is not on it");
	check(server->focus.focused_view() == view, "the window has the keyboard");
	std::optional<remote::SessionState> state = state_of("mac-mini");
	check(state && state->state == remote::State::connected && state->reason.empty(),
		"the state file says connected, with nothing to add");
	return after(100);
}

bool mac_drawn(const Image &screen) {
	return rgb(screen, on_output(250, 180)) == window_a && rgb(screen, on_output(550, 325)) == window_b
		&& rgb(screen, on_output(20, 20)) == backdrop;
}

Result screen_is_drawn() {
	if (auto wait = shot_until("mac", mac_drawn)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("mac");
	check(screen.has_value(), "the screen was shot");
	if (!screen) {
		return finish();
	}
	check(mac_drawn(*screen), "the Mac's windows and backdrop are drawn at their places, scaled to fit");
	check(rgb(*screen, {20, 360}) == 0 && rgb(*screen, {1260, 360}) == 0,
		"between black bars: the picture keeps its shape");
	check(rgb(*screen, {70, 360}) == backdrop && rgb(*screen, {1210, 360}) == backdrop,
		"and none of it is cut off");
	return after(100);
}

Result text_from_here_arrives() {
	std::string pasteboard = world_path + ".pasteboard";
	if (auto wait = wait_for(read_text(pasteboard) == "text from here")) {
		return *wait;
	}
	check(read_text(pasteboard) == "text from here",
		std::format("the selection here was pushed to the Mac's pasteboard ({})", read_text(pasteboard)));
	return after(100);
}

Result clicks() {
	inputs_before = mac_inputs();
	Point at = on_output(250, 175);
	click(at.x, at.y);
	at = on_output(100, 100);
	click(at.x, at.y, BTN_RIGHT);
	return after(300);
}

Result clicks_arrived() {
	if (auto wait = wait_for(pointer_then(inputs_before, 100, 100, 4, 0))) {
		return *wait;
	}
	check(pointer_was(inputs_before, 250, 175, 0), "the pointer moved to the Mac's pixel under it");
	check(pointer_was(inputs_before, 250, 175, 1), "a left press arrived there");
	check(pointer_was(inputs_before, 100, 100, 4), "a right press at the second point, as the right button");
	check(pointer_then(inputs_before, 100, 100, 4, 0), "and the buttons were let go after it");
	return after(100);
}

Result keys_typed() {
	inputs_before = mac_inputs();
	tap(KEY_A);
	chord(KEY_A, mods::shift);
	chord(KEY_V, mods::super);
	return after(400);
}

Result keys_arrived() {
	if (auto wait = wait_for(keys_hold(inputs_before, {{0xffe9, true}, {0x76, true}, {0x76, false}, {0xffe9, false}}))) {
		return *wait;
	}
	check(keys_hold(inputs_before, {{0x61, true}, {0x61, false}}), "a typed a is the keysym a, pressed and released");
	check(keys_hold(inputs_before, {{0xffe1, true}, {0x41, true}, {0x41, false}, {0xffe1, false}}),
		"with shift held it is A between Shift_L's press and release");
	check(keys_hold(inputs_before, {{0xffe9, true}, {0x76, true}, {0x76, false}, {0xffe9, false}}),
		"Super+V is Command (Alt_L) held over v");
	check(!keys_hold(inputs_before, {{0xffe3, true}}) && !keys_hold(inputs_before, {{0xff63, true}}),
		"no Control and no Insert reached the Mac");
	return after(100);
}

// The Mac's pasteboard changes, with no word to the session: nothing moves yet.
Result pasteboard_changes_silently() {
	world.pasteboard = "text on the Mac";
	write_world();
	return after(800);
}

Result nothing_moved() {
	check(selection_is_own(), "the selection here is still the one it was: the Mac gave no hint");
	world.cut_text = "text on the Mac";
	write_world();
	return after(300);
}

Result text_from_the_mac_arrives() {
	if (auto wait = wait_for(selection_is_a_clients())) {
		return *wait;
	}
	check(selection_is_a_clients(),
		"the Mac's word that its clipboard changed made the session own the selection here");
	ask_selection();
	return after(100);
}

Result text_is_the_macs() {
	if (auto wait = wait_for(selection_read())) {
		return *wait;
	}
	check(selection_text() == "text on the Mac", std::format("the text is the Mac's pasteboard ({})", selection_text()));
	return after(100);
}

// ---- the cursor and the scroll, over the screen window ----

// The Mac's pixel the pointer is put on, and the output pixel it is drawn at, where the Mac's
// arrow has its tip.
constexpr int over_x = 250, over_y = 175;
int pointer_px = 0, pointer_py = 0;
std::size_t scroll_from = 0;

bool arrow_at_pointer(const Image &screen) {
	return standin_arrow_off_near(screen, pointer_px, pointer_py) == 0;
}

Result the_pointer_moves_over_the_screen() {
	const Point at = on_output(over_x, over_y);
	pointer_px = static_cast<int>(std::lround(at.x));
	pointer_py = static_cast<int>(std::lround(at.y));
	move_to(at.x, at.y);
	return after(300);
}

Result it_is_the_macs_arrow() {
	if (auto wait = shot_with_cursor_until("cursor", arrow_at_pointer)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("cursor");
	check(screen.has_value() && arrow_at_pointer(*screen),
		"the pointer over the screen window is the Mac's arrow, tip at the pointer");
	return after(100);
}

Result a_wheel_step_goes_down_and_up() {
	scroll_from = mac_inputs();
	wheel(120);
	wheel(-120);
	return after(500);
}

Result the_steps_arrive() {
	auto arrived = [] {
		const std::vector<MacEvent> events = mac_events(log_path);
		return pointers_with(events, scroll_from, 16) >= 1 && pointers_with(events, scroll_from, 8) >= 1;
	};
	if (auto wait = wait_for(arrived())) {
		return *wait;
	}
	const std::vector<MacEvent> events = mac_events(log_path);
	check(pointers_with(events, scroll_from, 16) == 1 && pointers_with(events, scroll_from, 8) == 1,
		"a wheel step down is the button mask 16 and one up is 8, once each");
	check(pointers_all_at(events, scroll_from, over_x, over_y), "at the Mac pixel under the pointer");
	return after(100);
}

Result a_touchpad_scrolls_three_steps() {
	scroll_from = mac_inputs();
	touchpad_scroll(45);
	return after(500);
}

Result three_steps_arrive() {
	if (auto wait = wait_for(pointers_with(mac_events(log_path), scroll_from, 16) >= 3)) {
		return *wait;
	}
	const std::vector<MacEvent> events = mac_events(log_path);
	check(pointers_with(events, scroll_from, 16) == 3 && pointers_with(events, scroll_from, 8) == 0,
		"45 px of finger travel are three steps down");
	check(pointers_all_at(events, scroll_from, over_x, over_y), "at the Mac pixel under the pointer");
	return after(100);
}

Result disconnect() {
	kill(session.pid(), SIGTERM);
	return after(200);
}

Result disconnected() {
	if (auto wait = wait_for(!session.running() && mac_view() == nullptr && settled())) {
		return *wait;
	}
	check_ended("mac-mini", "Disconnected", false);
	check(server->canvas.desktops.size() == desktops_before, "the desktop the screen had is gone with it");
	check(titled("other") != nullptr, "and the other window is still there");
	return after(100);
}

Result ssh_lines() {
	std::string log = read_text(ssh_log_path);
	check(count_of(log, "-M -N -T -o ControlMaster=yes") == 1, "one ssh master was made for the session");
	check(count_of(log, "-W localhost:5900") == 1, "one tunnel to Screen Sharing ran over it");
	check(count_of(log, "-o ControlMaster=no") >= 2, "the tunnel and the commands are its clients");
	check(count_of(log, "pbcopy") >= 1 && count_of(log, "pbpaste") >= 1, "the clipboard went through pbcopy and pbpaste");
	int lines = count_of(log, "\n");
	check(count_of(log, "-o BatchMode=yes") == lines, "every ssh was run in batch mode");
	check(count_of(log, "-l marek") == lines, "as the account's user");
	return after(100);
}

Result second_session_starts() {
	world.scale = 2;
	write_world();
	start_session("studio");
	return after(300);
}

Result second_screen_opens() {
	View *view = titled("Studio");
	if (auto wait = wait_for(view != nullptr && state_is("studio", remote::State::connected) && settled())) {
		return *wait;
	}
	check(view != nullptr, "an account's second session opens its window");
	check(view != nullptr && std::string_view(view->shell_app_id()) == "wayland-canvas-remote.studio",
		"with the app id of its account");
	check(view != nullptr && picture_scale(*view) == 2, "drawn at scale 2, as the Mac's main display is");
	std::optional<remote::SessionState> state = state_of("studio");
	check(state && state->state == remote::State::connected && state->reason.empty(),
		"an account that shows its screen as one window has nothing to add to its row");
	if (view != nullptr) {
		view->close();
	}
	return after(300);
}

Result window_closed() {
	if (auto wait = wait_for(!session.running())) {
		return *wait;
	}
	check_ended("studio", "The window was closed", false);
	return finish();
}

// ---- the failures ----

std::deque<std::string> names;
std::vector<Step> failure_steps;

void failure_case(std::string name, const char *id, std::function<void()> prepare,
		std::function<std::optional<std::string>()> reason, bool prefix = false,
		std::function<void()> then = {}) {
	names.push_back(name + " starts");
	failure_steps.push_back({names.back(), [id, prepare = std::move(prepare)] {
		prepare();
		write_world();
		start_session(id);
		return after(300);
	}});
	if (then) {
		names.push_back(name + " connects");
		failure_steps.push_back({names.back(), [id, then = std::move(then)] {
			if (auto wait = wait_for(state_is(id, remote::State::connected) && settled())) {
				return *wait;
			}
			check(state_is(id, remote::State::connected), std::format("{}: it connected first", id));
			then();
			write_world();
			return after(300);
		}});
	}
	names.push_back(name + " ends");
	failure_steps.push_back({names.back(), [id, name, prefix, reason = std::move(reason)] {
		if (auto wait = wait_for(!session.running())) {
			return *wait;
		}
		std::optional<std::string> sentence = reason();
		check_ended(id, sentence.value_or(""), true, prefix);
		write_world();
		return after(100);
	}});
}

void reset_world() {
	world = World{};
}

void restart_mac() {
	std::filesystem::remove(world_path + ".port");
	mac.start({python_command, mac_command, "--world", world_path, "--port-file", scratch() + "/port",
		"--log", log_path});
	for (int i = 0; i < 100 && !file_exists(world_path + ".port"); i++) {
		usleep(50'000);
	}
}

void build_failures() {
	failure_case("a refused login", "refused", [] { reset_world(); world.refuse_login = true; },
		[] { return "The login was refused: a wrong password, or an account Screen Sharing does not let in"; });
	failure_case("an address that does not answer", "silent", [] {
		reset_world();
		mac.stop();
	}, [] { return std::format("{} cannot be reached: Screen Sharing does not answer on the Mac", address); },
		false, {});
	failure_case("Remote Login refused", "sshrefused", [] {
		reset_world();
		restart_mac();
		world.ssh_refuse = true;
	}, [] { return "Remote Login refused the connection: Permission denied (publickey)"; });
	// the sentence carries what the Mac's sshd printed without its escape sequence, with its invalid
	// bytes replaced and cut at 200 bytes
	failure_case("Remote Login refused with hostile words", "banner", [] {
		reset_world();
		world.ssh_refuse = true;
		world.ssh_error_line = hostile_line_json;
	}, [] { return "Remote Login refused the connection: " + hostile_words(200); });
	failure_case("a password the keyring lacks", "nopassword", [] { reset_world(); },
		[] { return "No password is kept for this account: save one on the Remote page"; });
	failure_case("this machine's address", "loopback", [] { reset_world(); },
		[] { return "127.0.0.1 is this machine, not the Mac: use the Mac's IP address"; });
	failure_case("this machine's name", "localhost", [] { reset_world(); },
		[] { return "localhost resolves to "; }, true);
	failure_case("a connection that drops", "dropped", [] { reset_world(); },
		[] { return std::format("The connection to {} dropped", address); }, false,
		[] { world.drop = true; });
	failure_case("a compositor that goes", "gone", [] { reset_world(); },
		[] { return "The compositor closed the connection"; }, false, [] {
			wl_client *found = nullptr, *each = nullptr;
			wl_list *clients = wl_display_get_client_list(server->display);
			wl_client_for_each(each, clients) {
				pid_t pid = 0;
				wl_client_get_credentials(each, &pid, nullptr, nullptr);
				if (pid == session_group) {
					found = each;
				}
			}
			check(found != nullptr, "the session is a client of the compositor");
			if (found != nullptr) {
				wl_client_destroy(found);
			}
		});
}

bool start_standins(const std::string &variant) {
	const char *session_bin = std::getenv("CANVAS_REMOTE_SESSION");
	python_command = std::getenv("CANVAS_STANDIN_PYTHON");
	mac_command = std::getenv("CANVAS_MAC_STANDIN");
	(void) session_bin;
	runtime_path = tmp_root() + "/rs-" + variant;
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	if (!start_private_buses(tmp_root() + "/sb-rs-" + variant)) {
		return false;
	}
	std::vector<std::string> argv = {python_command, std::getenv("CANVAS_SECRETS_STANDIN")};
	std::string json = R"({"version": 1, "accounts": [)";
	for (const Account &account : accounts) {
		if (account.has_password) {
			argv.insert(argv.end(), {"--item", std::format("application=wayland-canvas-remote,account={}:{}",
				account.id, password)});
		}
		json += std::format(R"({}{{"id": "{}", "name": "{}", "system": "macos", "address": "{}", "user": "marek", "windows": "{}"}})",
			&account == accounts ? "" : ", ", account.id, account.name, account.address, account.windows);
	}
	json += "]}";
	std::string accounts_file = std::format("{}/wayland-canvas/plugins/canvas.remote/accounts.json",
		std::getenv("XDG_STATE_HOME"));
	mkdir_p(accounts_file.substr(0, accounts_file.rfind('/')));
	write_file(accounts_file, json);
	if (!secrets.start(argv) || !secrets.prints("READY", 5000)
			|| !notifications.start({python_command, std::getenv("CANVAS_NOTIFICATIONS_STANDIN")})
			|| !notifications.prints("READY", 5000)) {
		std::fprintf(stderr, "remotescreen: a stand-in service did not start\n");
		return false;
	}
	world_path = scratch() + "/world.json";
	log_path = scratch() + "/input.jsonl";
	ssh_log_path = scratch() + "/ssh.log";
	write_world();
	// bin/ssh stands behind a wrapper that writes down each command line it was given
	std::string wrapper = scratch_dir("bin");
	write_script(wrapper + "/ssh", std::format("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '{}'\nexec '{}' \"$@\"\n",
		ssh_log_path, std::getenv("CANVAS_SSH_STANDIN")));
	put_first_on_path(wrapper);
	setenv("CANVAS_STANDIN_MAC", world_path.c_str(), 1);
	restart_mac();
	if (!file_exists(world_path + ".port")) {
		std::fprintf(stderr, "remotescreen: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

} // namespace

int main(int argc, char **argv) {
	std::string variant = argc > 1 ? argv[1] : "screen";
	if (variant != "screen" && variant != "failures") {
		std::fprintf(stderr, "remotescreen: no variant %s\n", variant.c_str());
		return 2;
	}
	if (!begin("remotescreen" + std::string(variant == "screen" ? "" : "-failures"),
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_STANDIN_PYTHON", "CANVAS_MAC_STANDIN",
				"CANVAS_SECRETS_STANDIN", "CANVAS_NOTIFICATIONS_STANDIN", "CANVAS_SSH_STANDIN"})) {
		return 2;
	}
	if (!start_standins(variant)) {
		stop_private_buses();
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	std::vector<Step> steps;
	if (variant == "screen") {
		steps = {
			{"devices and a window", devices_and_a_window, true},
			{"the other window maps", other_window_maps, true},
			{"the session writes its state file", session_writes_state, true},
			{"the screen opens fullscreen", screen_opens_fullscreen},
			{"the screen is drawn", screen_is_drawn},
			{"text from here arrives", text_from_here_arrives},
			{"clicks", clicks},
			{"clicks arrived", clicks_arrived},
			{"keys typed", keys_typed},
			{"keys arrived", keys_arrived},
			{"the pasteboard changes silently", pasteboard_changes_silently},
			{"nothing moved", nothing_moved},
			{"text from the Mac arrives", text_from_the_mac_arrives},
			{"text is the Mac's", text_is_the_macs},
			{"the pointer moves over the screen", the_pointer_moves_over_the_screen},
			{"it is the Mac's arrow", it_is_the_macs_arrow},
			{"a wheel step goes down and up", a_wheel_step_goes_down_and_up},
			{"the steps arrive", the_steps_arrive},
			{"a touchpad scrolls three steps", a_touchpad_scrolls_three_steps},
			{"three steps arrive", three_steps_arrive},
			{"disconnect", disconnect},
			{"disconnected", disconnected},
			{"the ssh command lines", ssh_lines},
			{"a second session starts", second_session_starts},
			{"the second screen opens", second_screen_opens},
			{"the window is closed", window_closed},
		};
	} else {
		build_failures();
		steps = {{"devices", [] { attach_pointer(); attach_keyboard(); return after(200); }, true}};
		steps.insert(steps.end(), failure_steps.begin(), failure_steps.end());
	}
	int status = run(options, std::move(steps));
	stop_private_buses();
	return status;
}
