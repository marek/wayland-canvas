// End-to-end scenario for the Remote page over the real session program
// (docs/intents/apps/remote-desktops.md, The Remote page, Error states): the real compositor, the
// real shell with canvas.settings and canvas.remote, the real wayland-canvas-remote, a stand-in
// Mac (remote-standins/mac.py and bin/ssh), a stand-in Secret Service holding each account's
// password and a stand-in notification server on private buses. Every press is a click on the
// settings window the shell draws, and every row is read off a screenshot. Nothing here reaches a
// network: the accounts have documentation addresses, which only the stand-in ssh is given.
//   reload    Connect on an account's row; the row says connected. The shell reloads, as an edit of
//             its config makes it: the session is the same process on the same ssh master with its
//             window still open, and the page opened again says connected on that row. Disconnect
//             on that page ends it and leaves nothing running.
//   failures  Connect on a row whose login the Mac refuses, on one whose address nothing answers
//             and on one whose Remote Login refuses. Each session ends with its sentence in its
//             state file and a notification, the row says it on the page, and no session, ssh or
//             tunnel process and no control socket is left. The row is read as pixels: under it
//             stands a row made by hand, from the same account fields and the sentence the intent
//             gives, and the two rows must be the same picture, where a row with the sentence's
//             last character changed is another.
// The shell runs with canvas.settings, canvas.remote and a probe of the scenario's own: every
// other plugin is switched off in shell.json.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <linux/input-event-codes.h>
#include <optional>
#include <span>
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
#include "remote/state_file.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr const char *password = "hunter2";
constexpr int connect_budget_ms = 30'000;
constexpr int gone_budget_ms = 10'000;
// The page reads its accounts file and every state file once a second.
constexpr int page_catches_up_ms = 2500;
constexpr auto key_again = std::chrono::seconds(4);

// The settings window as the shell draws it with the Remote tab chosen (UiTheme.qml, PanelCard.qml,
// SettingsPanel.qml, RemotePage.qml, AccountRow.qml): a card of equal tab shares, hanging from the
// bar's height at the output's middle, its page's header row, then the account rows.
constexpr int bar_h = 26;
constexpr int pad = 10;
constexpr int gap = 6;
constexpr int row_h = 32;
constexpr int row_inset = 8;
constexpr int control_h = 24;
constexpr int tab_share = 78;
constexpr int tabs = 7;
constexpr int idle_row_h = 44;
constexpr int card_w = tabs * tab_share + 2 * pad;
constexpr int page_x = (screen_w - card_w) / 2 + pad;
constexpr int page_w = card_w - 2 * pad;
constexpr int list_y = bar_h + pad + row_h + gap + row_h + gap;
// The tab row, from the card's top, and where the last tab, Remote, is.
constexpr int tabs_y = bar_h + pad;
constexpr int remote_tab_x = page_x + tab_share * tabs - tab_share / 2;
// A column inside every row's button, clear of its label and of its rounded corners.
constexpr int button_x = page_x + page_w - row_inset - 7;
constexpr uint32_t panel_fill = 0x1a1b26, accent = 0x7aa2f7, attention = 0xf7768e;

struct Entry {
	std::string id, name, address;
};

struct Failure {
	Entry account;
	std::string sentence;
	std::function<void()> prepare;
};

bool failures_variant = false;
Child secrets, notifications, mac;
std::string world_path, ssh_log_path, runtime_path, probe_path, state_dir, python_command;
std::chrono::steady_clock::time_point pressed;
int notified_before = 0;

struct World {
	bool refuse_login = false, ssh_refuse = false;
} world;

void write_world() {
	std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "refuse-login": {}, "screen": {{"width": 800, "height": 500, "scale": 1}}, )"
		R"("windows": [{{"id": 101, "app": "Finder", "pid": 400, "title": "Documents", "x": 100, "y": 80, "width": 300, "height": 200, "layer": 0, "color": "#3366cc"}}], )"
		R"("pasteboard": "", "cut-text": null, "drop": false, "ssh": {{"refuse": {}}}}})",
		password, world.refuse_login, world.ssh_refuse);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

// accounts.json holding `entries`; the page reads it again within a second.
void write_accounts(std::span<const Entry> entries) {
	std::string list;
	for (const Entry &entry : entries) {
		list += std::format(
			R"({}{{"id": "{}", "name": "{}", "system": "macos", "address": "{}", "user": "marek", "windows": "one-screen"}})",
			list.empty() ? "" : ", ", entry.id, entry.name, entry.address);
	}
	std::string path = std::format("{}/wayland-canvas/plugins/canvas.remote/accounts.json",
		std::getenv("XDG_STATE_HOME"));
	mkdir_p(path.substr(0, path.rfind('/')));
	write_file(path + ".new", std::format(R"({{"version": 1, "accounts": [{}]}})", list));
	std::filesystem::rename(path + ".new", path);
}

std::optional<remote::SessionState> state_of(std::string_view id) {
	return remote::parse_state(read_text(remote::state_path(state_dir, id)));
}

bool state_is(std::string_view id, remote::State wanted) {
	std::optional<remote::SessionState> state = state_of(id);
	return state && state->state == wanted;
}

// The state file a session that ended with `sentence` would have left.
void write_ended(const std::string &id, const std::string &sentence) {
	remote::SessionState state{.state = remote::State::ended, .reason = sentence, .pid = 0,
		.since = std::chrono::time_point_cast<std::chrono::seconds>(std::chrono::system_clock::now())};
	check(remote::write_state(state_dir, id, state), "a hand-made state file was written");
}

// The ssh masters and tunnels started so far.
int masters() {
	return count_of(read_text(ssh_log_path), "-M -N -T -o ControlMaster=yes");
}

int tunnels() {
	return count_of(read_text(ssh_log_path), "-W localhost:5900");
}

// ---- the stand-ins and the shell ----

bool start_standins(std::span<const Entry> real) {
	runtime_path = tmp_root() + "/rp-" + (failures_variant ? "failures" : "reload");
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	state_dir = runtime_path + "/wayland-canvas-remote";
	// What the shell does to the machine's settings goes to a file of the scenario's own.
	setenv("GSETTINGS_BACKEND", "keyfile", 1);
	if (!start_private_buses(tmp_root() + "/sb-rp-" + (failures_variant ? "f" : "r"))) {
		return false;
	}
	python_command = std::getenv("CANVAS_STANDIN_PYTHON");
	std::vector<std::string> argv = {python_command, std::getenv("CANVAS_SECRETS_STANDIN")};
	for (const Entry &entry : real) {
		argv.insert(argv.end(), {"--item",
			std::format("application=wayland-canvas-remote,account={}:{}", entry.id, password)});
	}
	if (!secrets.start(argv) || !secrets.prints("READY", 5000)
			|| !notifications.start({python_command, std::getenv("CANVAS_NOTIFICATIONS_STANDIN")})
			|| !notifications.prints("READY", 5000)) {
		std::fprintf(stderr, "remotepagelive: a stand-in service did not start\n");
		return false;
	}
	world_path = scratch() + "/world.json";
	ssh_log_path = scratch() + "/ssh.log";
	write_world();
	// bin/ssh stands behind a wrapper that writes down each command line it was given
	std::string wrapper = scratch_dir("bin");
	write_script(wrapper + "/ssh", std::format("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '{}'\nexec '{}' \"$@\"\n",
		ssh_log_path, std::getenv("CANVAS_SSH_STANDIN")));
	put_first_on_path(wrapper);
	setenv("CANVAS_STANDIN_MAC", world_path.c_str(), 1);
	mac.start({python_command, std::getenv("CANVAS_MAC_STANDIN"), "--world", world_path, "--port-file",
		scratch() + "/port", "--log", scratch() + "/input.jsonl"});
	for (int i = 0; i < 100 && !file_exists(world_path + ".port"); i++) {
		usleep(50'000);
	}
	if (!file_exists(world_path + ".port")) {
		std::fprintf(stderr, "remotepagelive: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

// The shell's world: canvas.settings, canvas.remote, and a probe that says the shell's parts were
// made.
void write_shell_world() {
	std::string config_dir = std::string(std::getenv("XDG_CONFIG_HOME")) + "/wayland-canvas";
	mkdir_p(config_dir);
	std::string plugins_dir = std::string(std::getenv("WAYLAND_CANVAS_BIN"));
	plugins_dir = std::filesystem::path(plugins_dir).parent_path().parent_path().string() + "/plugins";
	std::vector<std::string> ids;
	for (const auto &entry : std::filesystem::directory_iterator(plugins_dir)) {
		std::string id = entry.path().filename().string();
		if (entry.is_directory() && id != "canvas.remote" && id != "canvas.settings") {
			ids.push_back(id);
		}
	}
	std::ranges::sort(ids);
	std::string disabled;
	for (const std::string &id : ids) {
		disabled += std::format("{}\"{}\": {{\"enabled\": false}}", disabled.empty() ? "" : ", ", id);
	}
	write_file(config_dir + "/shell.json", std::format("{{\"plugins\": {{{}}}}}\n", disabled));
	std::string probe = std::string(std::getenv("XDG_DATA_HOME")) + "/wayland-canvas/plugins/canvas.probe";
	mkdir_p(probe);
	write_file(probe + "/plugin.json",
		"{\"id\": \"canvas.probe\", \"name\": \"Probe\", \"version\": \"1.0.0\", \"apiVersion\": 1,\n"
		" \"contributes\": {\"surfaces\": [{\"id\": \"probe\", \"entry\": \"Probe.qml\"}]}}\n");
	write_file(probe + "/Probe.qml",
		"import QtQuick\nimport Quickshell\nimport Quickshell.Io\n"
		"// The scenario's probe: says once that the shell's parts were made.\n"
		"Item {\n\tproperty var api: null\n"
		"\tFileView {\n\t\tid: out\n\t\tpath: Quickshell.env(\"CANVAS_PROBE_FILE\")\n"
		"\t\tblockWrites: true\n\t\tprintErrors: false\n\t}\n"
		"\tComponent.onCompleted: out.setText(\"up\\n\")\n}\n");
	probe_path = scratch() + "/probe.txt";
	std::filesystem::remove(probe_path);
	setenv("CANVAS_PROBE_FILE", probe_path.c_str(), 1);
}

LayerSurface *settings_window() {
	return layer_named("wayland-canvas-panel-settings");
}

// The shell made its parts and the settings window's anchor is there to open it from.
bool shell_is_up() {
	return read_text(probe_path) == "up\n" && layer_named("wayland-canvas-settings-anchor") != nullptr;
}

// ---- the settings window on a screenshot ----

uint32_t rgb(const Image &screen, int x, int y) {
	return screen.pixel(x, y) & 0xffffff;
}

// A colour channel is within a few of what the theme gives: text is antialiased, so a stroke's
// pixels are the colour at different strengths.
bool is_near(uint32_t pixel, uint32_t wanted, int tolerance = 10) {
	for (int shift : {0, 8, 16}) {
		if (std::abs(static_cast<int>((pixel >> shift) & 0xff) - static_cast<int>((wanted >> shift) & 0xff)) > tolerance) {
			return false;
		}
	}
	return true;
}

int pixels_of(const Image &screen, wlr_box box, uint32_t colour) {
	int count = 0;
	for (int y = std::max(box.y, 0); y < std::min(box.y + box.height, screen.height()); y++) {
		for (int x = std::max(box.x, 0); x < std::min(box.x + box.width, screen.width()); x++) {
			count += is_near(rgb(screen, x, y), colour);
		}
	}
	return count;
}

// The card's fill under the top edge's middle: the window is open.
bool card_up(const Image &screen) {
	return rgb(screen, screen_w / 2, bar_h + 3) == panel_fill;
}

// The Remote tab carries the chosen tab's tint and the first one the card's own fill.
bool remote_page_shows(const Image &screen) {
	return card_up(screen) && rgb(screen, remote_tab_x, tabs_y + 4) != panel_fill
		&& rgb(screen, page_x + tab_share / 2, tabs_y + 4) == panel_fill;
}

// The tops of the buttons of the page's rows: each a border over a hollow of the card's fill,
// control_h tall, found down a column clear of every label. A line across the whole page, the
// separator over the footer, is no button's top.
std::vector<int> button_tops(const Image &screen) {
	std::vector<int> tops;
	for (int y = list_y; y + control_h < screen.height(); y++) {
		if (rgb(screen, button_x, y) == panel_fill || rgb(screen, button_x, y - 1) != panel_fill
				|| rgb(screen, page_x + 2, y) != panel_fill) {
			continue;
		}
		bool hollow = rgb(screen, button_x, y + control_h - 1) != panel_fill
			&& rgb(screen, button_x, y + control_h) == panel_fill;
		for (int inside = y + 1; hollow && inside < y + control_h - 1; inside++) {
			hollow = rgb(screen, button_x, inside) == panel_fill;
		}
		if (hollow) {
			tops.push_back(y);
			y += control_h;
		}
	}
	return tops;
}

wlr_box row_at(int top, int height) {
	return {.x = page_x, .y = top, .width = page_w, .height = height};
}

// How many pixels differ between the row of `height` that starts at `a` and the one at `b`.
long rows_differ(const Image &screen, int a, int b, int height) {
	long count = 0;
	for (int y = 0; y < height && b + y < screen.height(); y++) {
		for (int x = page_x; x < page_x + page_w; x++) {
			count += rgb(screen, x, a + y) != rgb(screen, x, b + y);
		}
	}
	return count;
}

// The first row with no session: "Not connected" in the muted colour, a row of two lines, and
// nothing in the accent or the attention colour.
bool first_row_is_idle(const Image &screen) {
	std::vector<int> tops = button_tops(screen);
	return !tops.empty() && tops[0] == list_y + (idle_row_h - control_h) / 2
		&& pixels_of(screen, row_at(list_y, idle_row_h), accent) == 0
		&& pixels_of(screen, row_at(list_y, idle_row_h), attention) == 0;
}

// The accent colour is the connected label's alone.
bool first_row_connected(const Image &screen) {
	return pixels_of(screen, row_at(list_y, idle_row_h), accent) >= 8;
}

void click_button(const Image &screen, std::size_t index) {
	std::vector<int> tops = button_tops(screen);
	check(index < tops.size(), std::format("the page has a button on row {} ({} buttons)", index, tops.size()));
	if (index < tops.size()) {
		click(button_x, tops[index] + control_h / 2.0);
	}
}

// Out of the way of every row, so no button shows the pointer over it.
void park_the_pointer() {
	move_to(screen_w - 40, screen_h - 40);
}

// ---- opening the page ----

struct Table {
	std::deque<std::string> names;
	std::vector<Step> steps;

	void add(std::string name, std::function<Result()> run) {
		names.push_back(std::move(name));
		steps.push_back({names.back(), std::move(run)});
	}
};

// Super+I and a click on the Remote tab, as a user opens the page. The anchor is registered with
// the shell's parts, so a key pressed before it is pressed again.
void add_page_opens(Table &table, const std::string &when) {
	std::string slug = when;
	std::ranges::replace(slug, ' ', '-');
	table.add(when + ": the shell is up", [] {
		if (auto wait = wait_for(shell_is_up() && settings_window() == nullptr,
				{.budget_ms = connect_budget_ms})) {
			return *wait;
		}
		check(shell_is_up(), "the shell is up, with the settings window's anchor");
		park_the_pointer();
		pressed = {};
		return after(300);
	});
	table.add(when + ": the settings window opens", [] {
		if (settings_window() == nullptr && std::chrono::steady_clock::now() - pressed > key_again) {
			chord(KEY_I, mods::super);
			pressed = std::chrono::steady_clock::now();
		}
		if (auto wait = wait_for(settings_window() != nullptr, {.budget_ms = connect_budget_ms})) {
			return *wait;
		}
		check(settings_window() != nullptr, "Super+I opened the settings window");
		return after(300);
	});
	table.add(when + ": the Remote tab", [slug] {
		if (auto wait = shot_until(slug + "-card", card_up, {.budget_ms = connect_budget_ms})) {
			return *wait;
		}
		std::optional<Image> screen = read_shot(slug + "-card");
		check(screen && card_up(*screen), "the settings card hangs under the top edge's middle");
		click(remote_tab_x, tabs_y + row_h / 2.0);
		return after(300);
	});
	table.add(when + ": the Remote page", [slug] {
		if (auto wait = shot_until(slug + "-page", remote_page_shows)) {
			return *wait;
		}
		std::optional<Image> screen = read_shot(slug + "-page");
		check(screen && remote_page_shows(*screen), "the Remote tab is chosen");
		return after(100);
	});
}

// ---- what is left of a session ----

struct Process {
	pid_t pid;
	std::vector<std::string> argv;
};

std::string base_name(const std::string &path) {
	return path.substr(path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1);
}

// The processes of this run other than this one: those that carry its runtime directory.
std::vector<Process> processes_of_the_run() {
	const std::string want = "XDG_RUNTIME_DIR=" + runtime_path;
	std::vector<Process> found;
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
		bool ours = false;
		for (std::size_t at = environment.find(want); at != std::string::npos && !ours;
				at = environment.find(want, at + 1)) {
			bool starts = at == 0 || environment[at - 1] == '\0';
			bool ends = at + want.size() < environment.size() && environment[at + want.size()] == '\0';
			ours = starts && ends;
		}
		if (!ours) {
			continue;
		}
		Process process{.pid = pid, .argv = {}};
		std::string cmdline = read_text("/proc/" + name + "/cmdline");
		for (std::size_t from = 0; from < cmdline.size();) {
			std::size_t stop = cmdline.find('\0', from);
			stop = stop == std::string::npos ? cmdline.size() : stop;
			process.argv.push_back(cmdline.substr(from, stop - from));
			from = stop + 1;
		}
		found.push_back(std::move(process));
	}
	return found;
}

bool is_session(const Process &process) {
	return !process.argv.empty() && base_name(process.argv[0]) == "wayland-canvas-remote";
}

// An ssh the session started: the stand-in's script, run by its wrapper or by python.
bool is_ssh(const Process &process) {
	for (std::size_t i = 0; i < std::min<std::size_t>(2, process.argv.size()); i++) {
		if (base_name(process.argv[i]) == "ssh") {
			return true;
		}
	}
	return false;
}

// The session, ssh master and tunnel processes of the run, as their command lines.
std::string sessions_and_ssh() {
	std::string text;
	for (const Process &process : processes_of_the_run()) {
		if (!is_session(process) && !is_ssh(process)) {
			continue;
		}
		text += std::format("{}{}", text.empty() ? "" : "; ", process.pid);
		for (const std::string &word : process.argv) {
			text += " " + word;
		}
	}
	return text;
}

// The ssh control sockets the sessions keep beside their state files.
std::vector<std::string> control_sockets() {
	std::vector<std::string> found;
	std::error_code ec;
	for (std::filesystem::directory_iterator each(state_dir, ec), end; !ec && each != end; each.increment(ec)) {
		if (each->path().extension() == ".ssh") {
			found.push_back(each->path().string());
		}
	}
	return found;
}

bool nothing_runs() {
	return sessions_and_ssh().empty() && control_sockets().empty();
}

// ---- the reload variant ----

constexpr const char *mac_id = "mac-mini";
constexpr const char *mac_name = "Mac mini";
constexpr const char *mac_address = "192.0.2.10";

View *mac_window() {
	return titled(mac_name);
}

// The pid the ssh master wrote into its control socket's file.
pid_t master_pid() {
	std::vector<std::string> sockets = control_sockets();
	return sockets.size() == 1 ? static_cast<pid_t>(std::atoi(read_text(sockets[0]).c_str())) : 0;
}

// What the first connect left, for the reloaded shell to meet again.
View *window_before = nullptr;
remote::SessionState state_before;
pid_t master_before = 0;

Result the_page_lists_the_account() {
	if (auto wait = shot_until("idle", first_row_is_idle)) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("idle");
	check(screen && button_tops(*screen).size() == 1 && first_row_is_idle(*screen),
		"the page lists the account, with no session");
	check(!state_of(mac_id).has_value(), "and no state file is there");
	if (screen) {
		click_button(*screen, 0);
	}
	park_the_pointer();
	return after(300);
}

Result the_row_says_connected() {
	if (auto wait = wait_for(state_is(mac_id, remote::State::connected) && mac_window() != nullptr && settled(),
			{.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(state_is(mac_id, remote::State::connected), "the session's state file says connected");
	check(mac_window() != nullptr, "the Mac's screen is a window");
	if (auto wait = shot_until("connected", first_row_connected, {.budget_ms = page_catches_up_ms * 2})) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("connected");
	check(screen && first_row_connected(*screen) && button_tops(*screen).size() == 1,
		"the row says connected, in the accent colour, on the screen");
	return after(100);
}

Result the_session_is_noted_and_the_shell_reloads() {
	std::optional<remote::SessionState> state = state_of(mac_id);
	check(state.has_value(), "the state file is there");
	if (!state) {
		return finish();
	}
	state_before = *state;
	check(remote::pid_alive(state_before.pid), "the session program is running");
	window_before = mac_window();
	master_before = master_pid();
	check(master_before > 0 && remote::pid_alive(master_before), "its ssh master is running");
	check(masters() == 1 && tunnels() == 1, "through one master and one tunnel");
	check(notifications.count("NOTIFY") == 0, "and it said nothing");
	std::filesystem::remove(probe_path);
	std::string path = std::string(std::getenv("XDG_CONFIG_HOME")) + "/wayland-canvas/shell.json";
	write_file(path, read_text(path) + "\n");
	return after(300);
}

Result the_shell_has_reloaded() {
	if (auto wait = wait_for(read_text(probe_path) == "up\n", {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	check(read_text(probe_path) == "up\n", "the shell reloaded: its parts were made again");
	return after(page_catches_up_ms);
}

Result the_session_is_still_there() {
	std::optional<remote::SessionState> state = state_of(mac_id);
	check(state && state->state == remote::State::connected, "the state file still says connected");
	check(state && state->pid == state_before.pid && state->since == state_before.since,
		"the same session wrote it: the same pid, the same start");
	check(remote::pid_alive(state_before.pid), "that program is still running");
	check(master_pid() == master_before && remote::pid_alive(master_before), "on the same ssh master");
	check(masters() == 1 && tunnels() == 1, "and no ssh was started again");
	check(mac_window() != nullptr && mac_window() == window_before, "its window is still open, the same one");
	check(notifications.count("NOTIFY") == 0, "and nothing was said of it");
	return after(100);
}

Result the_reopened_row_says_connected() {
	if (auto wait = shot_until("reloaded", [](const Image &screen) {
			return first_row_connected(screen) && button_tops(screen).size() == 1;
		}, {.budget_ms = page_catches_up_ms * 2})) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("reloaded");
	check(screen && first_row_connected(*screen) && button_tops(*screen).size() == 1,
		"the page opened again says connected on that row, in the accent colour");
	if (screen) {
		click_button(*screen, 0); // Disconnect
	}
	park_the_pointer();
	return after(300);
}

Result disconnect_ends_it() {
	if (auto wait = wait_for(state_is(mac_id, remote::State::ended) && mac_window() == nullptr && nothing_runs(),
			{.budget_ms = gone_budget_ms})) {
		return *wait;
	}
	std::optional<remote::SessionState> state = state_of(mac_id);
	check(state && state->state == remote::State::ended && state->reason == "Disconnected",
		"Disconnect on the reloaded page ended the session, as \"Disconnected\"");
	check(!remote::pid_alive(state_before.pid), "its program is gone");
	check(mac_window() == nullptr, "its window closed");
	check(nothing_runs(), std::format("no session, ssh or tunnel and no control socket is left ({})",
		sessions_and_ssh()));
	return finish();
}

// ---- the failures variant ----

// What the row of an account that ended says, from the intent's error states.
const std::string refused_sentence =
	"The login was refused: a wrong password, or an account Screen Sharing does not let in";
const std::string unreachable_sentence =
	"192.0.2.12 cannot be reached: Screen Sharing does not answer on the Mac";
const std::string locked_sentence = "Remote Login refused the connection: Permission denied (publickey)";

std::string witness_id(const Failure &failure) {
	return failure.account.id + "-witness";
}

std::string decoy_id(const Failure &failure) {
	return failure.account.id + "-decoy";
}

// The sentence with its last character changed: a row that must not be taken for the real one.
std::string decoy_sentence(std::string sentence) {
	sentence.back() = '!';
	return sentence;
}

// The failing account's row, then the row made by hand with its sentence, then the decoy's: the
// rows are made from one name and address, so they differ only where the sentence does.
std::vector<Entry> rows_of(const Failure &failure) {
	Entry witness = failure.account, decoy = failure.account;
	witness.id = witness_id(failure);
	decoy.id = decoy_id(failure);
	return {failure.account, witness, decoy};
}

// The page lists the case's three rows, the first with no session.
bool case_listed(const Image &screen) {
	std::vector<int> tops = button_tops(screen);
	return tops.size() == 3 && first_row_is_idle(screen);
}

// The first row and the witness's are one picture, which the decoy's is not.
bool failure_shown(const Image &screen) {
	std::vector<int> tops = button_tops(screen);
	if (tops.size() != 3 || tops[1] - tops[0] <= idle_row_h) {
		return false;
	}
	int height = tops[1] - tops[0];
	return rows_differ(screen, list_y, list_y + height, height) == 0
		&& pixels_of(screen, row_at(list_y, height), attention) > 0;
}

Result case_lists(const Failure &failure) {
	failure.prepare();
	write_world();
	write_ended(witness_id(failure), failure.sentence);
	write_ended(decoy_id(failure), decoy_sentence(failure.sentence));
	std::vector<Entry> rows = rows_of(failure);
	write_accounts(rows);
	return after(page_catches_up_ms);
}

Result case_connects(const Failure &failure) {
	if (auto wait = shot_until(failure.account.id + "-listed", case_listed, {.budget_ms = page_catches_up_ms * 2})) {
		return *wait;
	}
	std::optional<Image> screen = read_shot(failure.account.id + "-listed");
	check(screen && case_listed(*screen), std::format("{}: the page lists the three rows, the first with no session",
		failure.account.name));
	if (!screen) {
		return finish();
	}
	notified_before = notifications.count("NOTIFY");
	click_button(*screen, 0);
	park_the_pointer();
	return after(300);
}

Result case_ends(const Failure &failure) {
	const std::string &name = failure.account.name;
	if (auto wait = wait_for(state_is(failure.account.id, remote::State::ended)
			&& notifications.count("NOTIFY") > notified_before, {.budget_ms = connect_budget_ms})) {
		return *wait;
	}
	std::optional<remote::SessionState> state = state_of(failure.account.id);
	check(state && state->state == remote::State::ended, std::format("{}: the state file says ended", name));
	check(state && state->reason == failure.sentence,
		std::format("{}: it says \"{}\" (got \"{}\")", name, failure.sentence, state ? state->reason : "no file"));
	if (auto wait = wait_for(nothing_runs(), {.budget_ms = gone_budget_ms})) {
		return *wait;
	}
	check(nothing_runs(), std::format("{}: no session, ssh or tunnel and no control socket is left ({})", name,
		sessions_and_ssh()));
	check(state && !remote::pid_alive(state->pid), std::format("{}: its program is gone", name));
	check(notifications.count("NOTIFY") == notified_before + 1,
		std::format("{}: one notification ({})", name, notifications.since(0)));
	check(notifications.said_line(std::format("NOTIFY wayland-canvas-remote | {} | {}", name, failure.sentence)),
		std::format("{}: the notification carries the same sentence", name));
	return after(100);
}

Result case_page(const Failure &failure) {
	const std::string shot_name = failure.account.id + "-ended";
	if (auto wait = shot_until(shot_name, failure_shown, {.budget_ms = page_catches_up_ms * 2})) {
		return *wait;
	}
	std::optional<Image> screen = read_shot(shot_name);
	check(screen && failure_shown(*screen), std::format("{}: the row says \"{}\": it is the picture of a row "
		"made by hand with that sentence", failure.account.name, failure.sentence));
	if (screen) {
		std::vector<int> tops = button_tops(*screen);
		int height = tops.size() == 3 ? tops[1] - tops[0] : 0;
		check(height > idle_row_h && rows_differ(*screen, list_y, list_y + 2 * height, height) > 0,
			std::format("{}: and not the picture of the row with the sentence's last character changed",
				failure.account.name));
	}
	return after(100);
}

// ---- what is left ----

// Nothing of the run stays up once the compositor is gone: the shell goes with its display. What
// does not is killed, and said.
void check_nothing_is_left() {
	std::vector<Process> left;
	for (int i = 0; i < 100; i++) {
		left = processes_of_the_run();
		if (left.empty()) {
			break;
		}
		usleep(100'000);
	}
	check(left.empty(), std::format("nothing of the run is left running ({} processes)", left.size()));
	for (const Process &process : left) {
		kill(process.pid, SIGKILL);
	}
}

} // namespace

int main(int argc, char **argv) {
	std::string variant = argc > 1 ? argv[1] : "reload";
	if (variant != "reload" && variant != "failures") {
		std::fprintf(stderr, "remotepagelive: no variant %s\n", variant.c_str());
		return 2;
	}
	failures_variant = variant == "failures";
	if (!begin(failures_variant ? "remotepagelive-failures" : "remotepagelive",
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_STANDIN_PYTHON", "CANVAS_MAC_STANDIN",
				"CANVAS_SECRETS_STANDIN", "CANVAS_NOTIFICATIONS_STANDIN", "CANVAS_SSH_STANDIN"})) {
		return 2;
	}
	scratch_env("XDG_DATA_HOME", "xdg-data");

	std::vector<Failure> cases = {
		{{"refused-mac", "Refused Mac", "192.0.2.10"}, refused_sentence, [] { world = {.refuse_login = true}; }},
		{{"locked-mac", "Locked Mac", "192.0.2.11"}, locked_sentence, [] { world = {.ssh_refuse = true}; }},
		{{"far-mac", "Far Mac", "192.0.2.12"}, unreachable_sentence, [] {
			world = {};
			mac.stop();
		}},
	};
	std::vector<Entry> real;
	if (failures_variant) {
		for (const Failure &failure : cases) {
			real.push_back(failure.account);
		}
	} else {
		real.push_back({mac_id, mac_name, mac_address});
	}
	if (!start_standins(real)) {
		stop_private_buses();
		return 2;
	}
	// The page shows the first case's rows when it opens; each case writes its own again.
	if (failures_variant) {
		write_ended(witness_id(cases[0]), cases[0].sentence);
		write_ended(decoy_id(cases[0]), decoy_sentence(cases[0].sentence));
		write_accounts(rows_of(cases[0]));
	} else {
		write_accounts(real);
	}
	write_shell_world();

	Table table;
	table.add("devices", [] {
		attach_pointer();
		attach_keyboard();
		return after(300);
	});
	if (failures_variant) {
		add_page_opens(table, "first open");
		for (const Failure &failure : cases) {
			table.add(failure.account.name + " is listed", [&failure] { return case_lists(failure); });
			table.add(failure.account.name + " connects", [&failure] { return case_connects(failure); });
			table.add(failure.account.name + " ends", [&failure] { return case_ends(failure); });
			table.add(failure.account.name + " on the page", [&failure] { return case_page(failure); });
		}
		table.add("the run ends", [] { return finish(); });
	} else {
		add_page_opens(table, "first open");
		table.add("the page lists the account", the_page_lists_the_account);
		table.add("the row says connected", the_row_says_connected);
		table.add("the session is noted", the_session_is_noted_and_the_shell_reloads);
		table.add("the shell has reloaded", the_shell_has_reloaded);
		table.add("the session is still there", the_session_is_still_there);
		add_page_opens(table, "second open");
		table.add("the reopened row says connected", the_reopened_row_says_connected);
		table.add("disconnect ends it", disconnect_ends_it);
	}

	Options options;
	options.own_session_files = true;
	int status = run(options, std::move(table.steps));
	stop_private_buses();
	check_nothing_is_left();
	return status != 0 || failures() != 0 ? 1 : 0;
}
