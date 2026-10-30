// End-to-end scenario for `wayland-canvas-remote check` (src/remote/check.cpp): the real program
// against the stand-in Mac (remote-standins/mac.py and bin/ssh) and a stand-in Secret Service on
// private buses. Each case runs the check on one account and asserts the JSON lines it printed, in
// order, its exit status, the commands it sent the Mac, and that no process of it and no ssh control
// socket is left behind: every part passing through Remote Login and directly, then each way a part
// fails, and a check that is ended by a signal while it waits.
//
// The Mac's address is a documentation address, which the connect shim (remote-standins/
// connect_redirect.c) sends to the stand-in's port: Remote Login's to a socket this scenario
// listens on, Screen Sharing's to mac.py.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/files.h"
#include "harness/run.h"

using namespace harness;

namespace {

constexpr const char *password = "hunter2";
constexpr const char *address = "192.0.2.10";
constexpr const char *sharing = "System Settings > General > Sharing";
constexpr const char *ssh_program = "/usr/libexec/sshd-keygen-wrapper";

struct Account {
	const char *id, *name, *system, *address, *connection;
	// What the keyring holds for it; null when it holds nothing
	const char *password;
};
constexpr Account accounts[] = {
	{"mac-mini", "Mac mini", "macos", address, "ssh", password},
	{"wrongpw", "Wrong password", "macos", address, "ssh", "not-hunter2"},
	{"nopassword", "Nameless Mac", "macos", address, "ssh", nullptr},
	{"loopback", "Loopback Mac", "macos", "127.0.0.1", "ssh", password},
	{"direct", "Direct Mac", "macos", address, "direct", password},
	{"windows", "Windows PC", "windows", "192.0.2.20", "ssh", password},
};

// What the Mac says about itself, which the cases change.
struct World {
	bool ssh_refuse = false, accessibility = true, locked = false, titles = true;
	// Printed in place of the window list's line
	std::optional<std::string> window_list;
} world;

Child secrets, mac, check_run;
int listener = -1;
// Where the connect shim sends Remote Login's and Screen Sharing's ports: the listener's, mac.py's,
// or one that answers nothing
int listener_port = 0, closed_port = 0, mac_port = 0;
int ssh_to = 0, rfb_to = 0;
pid_t check_group = -1;
std::string world_path, log_path, ssh_log_path, runtime_path, run_script, pid_path;
std::string python_command, mac_command;
std::size_t ssh_log_before = 0, mac_log_before = 0;

void write_world() {
	std::string window_list = world.window_list ? std::format("\"{}\"", *world.window_list) : "null";
	std::string json = std::format(
		R"({{"user": "marek", "password": "{}", "screen": {{"width": 800, "height": 500, "scale": 1}}, )"
		R"("windows": [{{"id": 101, "app": "Finder", "pid": 400, "title": "{}", "x": 100, "y": 80, )"
		R"("width": 300, "height": 200, "layer": 0, "color": "#3366cc"}}, {{"id": 102, "app": "Notes", )"
		R"("pid": 401, "title": "{}", "x": 450, "y": 250, "width": 200, "height": 150, "layer": 0, )"
		R"("color": "#cc6633"}}], "locked": {}, "ssh": {{"refuse": {}, "accessibility": {}, )"
		R"("window-list": {}}}}})",
		password, world.titles ? "Documents" : "", world.titles ? "Todo" : "", world.locked,
		world.ssh_refuse, world.accessibility, window_list);
	write_file(world_path + ".new", json);
	std::filesystem::rename(world_path + ".new", world_path);
}

// The port of a socket on 127.0.0.1: one that listens, or one that is closed again at once so that
// nothing answers on it. 0 when none could be made.
int open_port(bool listening) {
	const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	sockaddr_in at{};
	at.sin_family = AF_INET;
	at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	socklen_t size = sizeof at;
	if (fd < 0 || bind(fd, reinterpret_cast<sockaddr *>(&at), sizeof at) != 0
			|| getsockname(fd, reinterpret_cast<sockaddr *>(&at), &size) != 0
			|| (listening && listen(fd, 64) != 0)) {
		if (fd >= 0) {
			close(fd);
		}
		return 0;
	}
	if (listening) {
		listener = fd;
	} else {
		close(fd);
	}
	return ntohs(at.sin_port);
}

void restart_mac() {
	std::filesystem::remove(world_path + ".port");
	mac.start({python_command, mac_command, "--world", world_path, "--port-file", scratch() + "/port",
		"--log", log_path});
	for (int i = 0; i < 100 && !file_exists(world_path + ".port"); i++) {
		usleep(50'000);
	}
}

// ---- what the check should print ----

std::string quoted(std::string_view text) {
	std::string out;
	for (const char c : text) {
		if (c == '"' || c == '\\') {
			out += '\\';
		}
		out += c;
	}
	return out;
}

std::string part(std::string_view name, bool ok, std::string_view label, std::string_view detail,
		std::string_view fix = {}) {
	return std::format(R"({{"part":"{}","ok":{},"label":"{}","detail":"{}","fix":"{}"}})", name, ok, label,
		quoted(detail), quoted(fix));
}

std::string not_checked(std::string_view name, std::string_view label, std::string_view needs) {
	return std::format(R"({{"part":"{}","ok":false,"skipped":true,"label":"{}","detail":"Not checked: needs {}","fix":""}})",
		name, label, needs);
}

std::string address_ok(int port) {
	return part("address", true, "Address", std::format("{} answers on port {}", address, port));
}
const std::string login_ok = part("login", true, "Login", "Screen Sharing accepted marek");
const std::string remote_login_ok = part("remote-login", true, "Remote Login", "macOS 15.7.7");
const std::string list_ok = part("window-list", true, "Window list", "2 windows on screen, 2 of them ordinary");
const std::string titles_ok = part("titles", true, "Titles", "2 of 2 windows have titles");
const std::string raise_ok = part("raise", true, "Raise", R"(Brought "Documents" of Finder to the front)");

// A check that stops at the address: the failed part, every other part not checked, and the status
std::vector<std::string> stops_at_address(std::string_view detail, std::string_view fix) {
	return {part("address", false, "Address", detail, fix), not_checked("login", "Login", "Address"),
		not_checked("remote-login", "Remote Login", "Address"),
		not_checked("window-list", "Window list", "Address"), not_checked("titles", "Titles", "Address"),
		not_checked("raise", "Raise", "Address"), "exit 1"};
}

const std::string sharing_login_fix = std::format(
	"Turn on Screen Sharing in {}. This session speaks to Apple's Screen Sharing, which that switch turns "
	"on, not to another VNC server.", sharing);
const std::string remote_login_fix = std::format(
	"Turn on Remote Login in {}, allow marek there, and install this machine's key: ssh-copy-id "
	"marek@{}", sharing, address);
const std::string refused_sentence = "Remote Login refused the connection: Permission denied (publickey)";
const std::string no_password = part("login", false, "Login",
	"No password is kept for this account: save one on the Remote page",
	"Edit the account on the Remote page and enter marek's password: it is kept in the keyring.");

// ---- the cases ----

struct Case {
	std::string name;
	const char *id;
	std::function<void()> prepare;
	// What the check prints, then `exit <status>`
	std::vector<std::string> lines;
	// Ssh masters and tunnels the check starts; raises it sends
	int masters = 1, tunnels = 1, raises = 0;
	// Not empty: the check is sent SIGTERM once it has printed this many lines
	std::size_t end_after = 0;
};

std::deque<Case> cases;
std::deque<std::string> names;
std::vector<Step> case_steps;

void reset_world() {
	world = World{};
	if (!mac.running()) {
		restart_mac();
	}
	mac_port = std::atoi(read_text(world_path + ".port").c_str());
	ssh_to = listener_port;
	rfb_to = mac_port;
}

// The check's lines so far: what its wrapper printed, which ends with the status the check exited with.
std::vector<std::string> printed() {
	std::vector<std::string> lines;
	std::string_view rest = check_run.said();
	while (!rest.empty()) {
		const std::size_t end = rest.find('\n');
		lines.emplace_back(rest.substr(0, end));
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
	}
	return lines;
}

bool group_gone() {
	return kill(-check_group, 0) != 0 && errno == ESRCH;
}

bool control_left() {
	const std::string directory = runtime_path + "/wayland-canvas-remote";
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

void start_check(const char *id) {
	ssh_log_before = read_text(ssh_log_path).size();
	mac_log_before = read_text(log_path).size();
	setenv("CANVAS_CONNECT_REDIRECT", std::format("{0}:22=127.0.0.1:{1} {0}:5900=127.0.0.1:{2}",
		address, ssh_to, rfb_to).c_str(), 1);
	check_run.start({run_script, id}, {.own_group = true});
	check_group = check_run.pid();
}

// What of `log` was written since `from`.
std::string since(const std::string &path, std::size_t from) {
	return read_text(path).substr(from);
}

void case_ended(const Case &one) {
	const std::vector<std::string> got = printed();
	check(got.size() == one.lines.size(), std::format("{}: {} line(s), {} expected: {}", one.id, got.size(),
		one.lines.size(), check_run.since(0)));
	for (std::size_t i = 0; i < got.size() && i < one.lines.size(); i++) {
		check(got[i] == one.lines[i], std::format("{}: line {} is {} (got {})", one.id, i + 1, one.lines[i], got[i]));
	}
	check(group_gone(), std::format("{}: no process of the check is left", one.id));
	check(!control_left(), std::format("{}: and no ssh control socket", one.id));
	const std::string ssh = since(ssh_log_path, ssh_log_before);
	check(count_of(ssh, "-M -N -T -o ControlMaster=yes") == one.masters,
		std::format("{}: {} ssh master(s) (the log: {})", one.id, one.masters, ssh));
	check(count_of(ssh, "-W localhost:5900") == one.tunnels, std::format("{}: {} tunnel(s) to Screen Sharing", one.id, one.tunnels));
	check(count_of(since(log_path, mac_log_before), R"("type": "raise")") == one.raises,
		std::format("{}: {} raise(s) sent", one.id, one.raises));
}

void add_case(std::string name, const char *id, std::function<void()> prepare, std::vector<std::string> lines,
		int masters = 1, int tunnels = 1, int raises = 0, std::size_t end_after = 0) {
	cases.push_back({std::move(name), id, std::move(prepare), std::move(lines), masters, tunnels, raises, end_after});
	const Case &one = cases.back();
	names.push_back(one.name + " starts");
	case_steps.push_back({names.back(), [&one] {
		reset_world();
		one.prepare();
		write_world();
		start_check(one.id);
		return after(200);
	}});
	names.push_back(one.name + " ends");
	case_steps.push_back({names.back(), [&one] {
		if (one.end_after > 0) {
			if (auto wait = act_when(printed().size() >= one.end_after, [] {
				// the check itself, not the shell around it
				int pid = std::atoi(read_text(pid_path).c_str());
				if (pid > 0) {
					kill(pid, SIGTERM);
				}
			})) {
				return *wait;
			}
		}
		if (auto wait = wait_for(!check_run.running(), {100, 30'000})) {
			return *wait;
		}
		case_ended(one);
		return after(100);
	}});
}

void build_cases() {
	const std::string pass_port22 = address_ok(22);
	add_case("every part passes", "mac-mini", [] {},
		{pass_port22, login_ok, remote_login_ok, list_ok, titles_ok, raise_ok, "exit 0"}, 1, 1, 1);
	add_case("a direct account passes", "direct", [] {},
		{address_ok(5900), login_ok, remote_login_ok, list_ok, titles_ok, raise_ok, "exit 0"}, 1, 0, 1);

	add_case("a wrong password", "wrongpw", [] {},
		{pass_port22,
			part("login", false, "Login",
				"The login was refused: a wrong password, or an account Screen Sharing does not let in",
				std::format("Either the password is wrong: enter marek's password again on the Remote page. Or "
					"Screen Sharing does not let marek in: turn on Screen Sharing in {0}, press its (i) button "
					"and add marek under Allow access for.", sharing)),
			remote_login_ok, list_ok, titles_ok, raise_ok, "exit 1"}, 1, 1, 1);
	add_case("Remote Login refused", "mac-mini", [] { world.ssh_refuse = true; },
		{pass_port22, not_checked("login", "Login", "Remote Login"),
			part("remote-login", false, "Remote Login", refused_sentence, remote_login_fix),
			not_checked("window-list", "Window list", "Remote Login"),
			not_checked("titles", "Titles", "Remote Login"), not_checked("raise", "Raise", "Remote Login"),
			"exit 1"}, 1, 0);
	add_case("a direct account whose Remote Login is refused", "direct", [] { world.ssh_refuse = true; },
		{address_ok(5900), login_ok,
			part("remote-login", false, "Remote Login", refused_sentence,
				"Without it this account has no window list and no clipboard, though its screen works. "
				+ remote_login_fix),
			not_checked("window-list", "Window list", "Remote Login"),
			not_checked("titles", "Titles", "Remote Login"), not_checked("raise", "Raise", "Remote Login"),
			"exit 1"}, 1, 0);
	add_case("no Screen Sharing", "mac-mini", [] { mac.stop(); },
		{pass_port22,
			part("login", false, "Login", std::format("{} cannot be reached: Screen Sharing does not answer on the Mac", address),
				sharing_login_fix),
			remote_login_ok, list_ok, titles_ok, raise_ok, "exit 1"}, 1, 1, 1);
	add_case("a direct account with no Screen Sharing", "direct", [] { mac.stop(); },
		stops_at_address(std::format("{} cannot be reached: nothing answers on port 5900 (connection refused)", address),
			std::format("Check that the Mac is on, awake and on the same network as this machine, and that "
				"Screen Sharing is on in {} (it listens on port 5900).", sharing)), 0, 0);
	add_case("no Remote Login port", "mac-mini", [] { ssh_to = closed_port; },
		stops_at_address(std::format("{} cannot be reached: nothing answers on port 22 (connection refused)", address),
			std::format("Check that the Mac is on, awake and on the same network as this machine, and that "
				"Remote Login is on in {} (it listens on port 22). When Remote Login is on another port, "
				"write it in the address as host:port.", sharing)), 0, 0);

	add_case("a window list that is locked", "mac-mini", [] { world.locked = true; },
		{pass_port22, login_ok, remote_login_ok,
			part("window-list", false, "Window list",
				"The Mac is locked, or at its login window: it has no windows to list",
				"Unlock the Mac, waking it first if it sleeps. Until then a session shows its screen as one "
				"window."),
			not_checked("titles", "Titles", "Window list"), not_checked("raise", "Raise", "Window list"),
			"exit 1"});
	add_case("windows with no titles", "mac-mini", [] { world.titles = false; },
		{pass_port22, login_ok, remote_login_ok, list_ok,
			part("titles", false, "Titles", "None of 2 windows has a title",
				std::format("Grant Screen Recording to {}: System Settings > Privacy & Security > Screen & System "
					"Audio Recording, press +, then Cmd+Shift+G and type that path. Until then a window is "
					"titled by its app's name.", ssh_program)),
			part("raise", true, "Raise", "Brought a window of Finder to the front"), "exit 1"}, 1, 1, 1);
	add_case("Accessibility not granted", "mac-mini", [] { world.accessibility = false; },
		{pass_port22, login_ok, remote_login_ok, list_ok, titles_ok,
			part("raise", false, "Raise",
				R"(The Mac refused to bring "Documents" of Finder to the front: Accessibility is not granted to the SSH side)",
				std::format("Grant Accessibility to {}: System Settings > Privacy & Security > Accessibility, "
					"press +, then Cmd+Shift+G and type that path.", ssh_program)),
			"exit 1"}, 1, 1, 1);

	add_case("this machine's address", "loopback", [] {},
		stops_at_address("127.0.0.1 is this machine, not the Mac: use the Mac's IP address",
			"Write the Mac's own IP address in the account's Address (System Settings > Network on the Mac "
			"shows it): a name that does not resolve here, or that resolves to this machine, cannot reach "
			"the Mac."), 0, 0);
	add_case("no password in the keyring", "nopassword", [] {},
		{pass_port22, no_password, remote_login_ok, list_ok, titles_ok, raise_ok, "exit 1"}, 1, 0, 1);
	add_case("a Windows account", "windows", [] {},
		{part("system", false, "System", "Windows machines are not supported yet: check covers macOS only"),
			"exit 1"}, 0, 0);
	add_case("a check ended while it waits", "direct", [] { rfb_to = listener_port; },
		{address_ok(5900), "exit 1"}, 0, 0, 0, 1);
}

bool start_standins() {
	python_command = std::getenv("CANVAS_STANDIN_PYTHON");
	mac_command = std::getenv("CANVAS_MAC_STANDIN");
	runtime_path = tmp_root() + "/rc";
	fresh_dir(runtime_path);
	chmod(runtime_path.c_str(), 0700);
	setenv("XDG_RUNTIME_DIR", runtime_path.c_str(), 1);
	if (!start_private_buses(tmp_root() + "/sb-rc")) {
		return false;
	}
	std::vector<std::string> argv = {python_command, std::getenv("CANVAS_SECRETS_STANDIN")};
	std::string json = R"({"version": 1, "accounts": [)";
	for (const Account &account : accounts) {
		if (account.password != nullptr) {
			argv.insert(argv.end(), {"--item", std::format("application=wayland-canvas-remote,account={}:{}",
				account.id, account.password)});
		}
		json += std::format(R"({}{{"id": "{}", "name": "{}", "system": "{}", "address": "{}", "user": "marek", )"
			R"("windows": "one-by-one", "connection": "{}"}})",
			&account == accounts ? "" : ", ", account.id, account.name, account.system, account.address,
			account.connection);
	}
	json += "]}";
	const std::string accounts_file = std::format("{}/wayland-canvas/plugins/canvas.remote/accounts.json",
		std::getenv("XDG_STATE_HOME"));
	mkdir_p(accounts_file.substr(0, accounts_file.rfind('/')));
	write_file(accounts_file, json);
	if (!secrets.start(argv) || !secrets.prints("READY", 5000)) {
		std::fprintf(stderr, "remotecheck: the stand-in Secret Service did not start\n");
		return false;
	}
	listener_port = open_port(true);
	closed_port = open_port(false);
	if (listener_port == 0 || closed_port == 0) {
		std::fprintf(stderr, "remotecheck: no local port to stand in for Remote Login\n");
		return false;
	}
	world_path = scratch() + "/world.json";
	log_path = scratch() + "/input.jsonl";
	ssh_log_path = scratch() + "/ssh.log";
	pid_path = scratch() + "/check.pid";
	write_world();
	// bin/ssh stands behind a wrapper that writes down each command line it was given
	const std::string wrapper = scratch_dir("bin");
	write_script(wrapper + "/ssh", std::format("#!/bin/sh\nprintf '%s\\n' \"$*\" >> '{}'\nexec '{}' \"$@\"\n",
		ssh_log_path, std::getenv("CANVAS_SSH_STANDIN")));
	put_first_on_path(wrapper);
	setenv("CANVAS_STANDIN_MAC", world_path.c_str(), 1);
	// The check runs behind a shell that says how it exited, and which of its pids to signal
	run_script = scratch() + "/run-check.sh";
	write_script(run_script, std::format(
		"#!/bin/sh\nLD_PRELOAD='{}' '{}' check \"$1\" &\necho $! > '{}'\nwait $!\necho \"exit $?\"\n",
		std::getenv("CANVAS_CONNECT_REDIRECT_SO"), std::getenv("CANVAS_REMOTE_SESSION"), pid_path));
	restart_mac();
	if (!file_exists(world_path + ".port")) {
		std::fprintf(stderr, "remotecheck: the stand-in Mac did not start\n");
		return false;
	}
	return true;
}

} // namespace

int main() {
	if (!begin("remotecheck",
			{"WAYLAND_CANVAS_BIN", "CANVAS_REMOTE_SESSION", "CANVAS_STANDIN_PYTHON", "CANVAS_MAC_STANDIN",
				"CANVAS_SECRETS_STANDIN", "CANVAS_SSH_STANDIN", "CANVAS_CONNECT_REDIRECT_SO"})) {
		return 2;
	}
	if (!start_standins()) {
		stop_private_buses();
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	build_cases();
	std::vector<Step> steps = {{"the stand-ins are up", [] { return after(0); }, true}};
	steps.insert(steps.end(), case_steps.begin(), case_steps.end());
	const int status = run(options, std::move(steps));
	if (listener >= 0) {
		close(listener);
	}
	stop_private_buses();
	return status;
}
