// End-to-end scenario for xdg-session-management-v1 across logins
// (docs/intents/workspace/restore-at-login.md), with the session client
// (tests/clients/session-client.c) as the app and three runs of the compositor
// over one scratch state directory, each owning the session files:
//   launch    the app asks for a session with no id and names its window: the
//             compositor makes the id (`created`), keeps the window's box in
//             app-sessions.json while the window is moved, and writes it again
//             when the session ends, as session.json lists the window at the
//             same box.
//   login     the next login brings back what the last one ended with and
//             reopens the app through its desktop entry, whose Exec carries the
//             id: the app is told its session and its window are restored, and
//             the window is at the box its name holds, at that size and not at
//             the size the app asks for. A second instance of the app asking for
//             the same session takes it: the first is told it was replaced.
//   ordinary  with `restore = off`, an app asking for its window back on an
//             ordinary launch gets the saved size and opens where the user is
//             looking, not at the saved box, which no screen shows.
#include <cstdlib>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core/box.h"
#include "core/config.h"
#include "core/fs.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/control.h"
#include "harness/files.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "restore/app_sessions.h"
#include "restore/saved_session.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr const char *app_id = "canvas.test.restore-protocol";
constexpr const char *main_name = "main";
constexpr const char *second_name = "second";
constexpr const char *main_title = "protocol-main";
constexpr const char *second_title = "protocol-second";
// The size the app asks to open at once it has a session: a saved size beats it.
constexpr const char *asked_size = "100x70";
// Where the window is moved to, in turn: clear of the desktop the screen shows.
constexpr int first_x = 1700, first_y = 900;
constexpr int last_x = 1500, last_y = 1100;
constexpr std::size_t session_id_length = 32;
constexpr int keep_budget_ms = 20'000;
constexpr int login_budget_ms = 30'000;

std::string session_id;
wlr_box last_box{}; // the window's box when the first run ended
// The app's instances: the launch of the first run, the second one of the
// login, the ordinary launch of the third run.
Child launched, taker, ordinary;
std::string login_log; // what the instance the login reopened said

std::string state_file(const char *name) {
	return std::format("{}/{}/{}", std::getenv("XDG_STATE_HOME"), config::session_state_dir,
		name);
}

std::vector<std::string_view> lines_of(std::string_view text) {
	std::vector<std::string_view> lines;
	while (!text.empty()) {
		std::size_t end = text.find('\n');
		lines.push_back(text.substr(0, end));
		text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
	}
	return lines;
}

bool has_line(std::string_view text, std::string_view line) {
	for (std::string_view each : lines_of(text)) {
		if (each == line) {
			return true;
		}
	}
	return false;
}

// The id on the `created <id>` line; empty before the app said one.
std::string created_id(std::string_view said) {
	constexpr std::string_view prefix = "created ";
	for (std::string_view each : lines_of(said)) {
		if (each.starts_with(prefix)) {
			return std::string{each.substr(prefix.size())};
		}
	}
	return {};
}

// What app-sessions.json holds of the window `name` in the session.
std::optional<restore::SavedToplevel> kept_window(std::string_view name) {
	std::optional<std::string> text = fs::read_text_file(state_file(config::app_sessions_file));
	if (!text.has_value()) {
		return std::nullopt;
	}
	std::expected<restore::AppSessions, std::string> sessions =
		restore::app_sessions_from_json(*text);
	const restore::SavedToplevel *window = sessions.has_value()
		? sessions->find_toplevel(session_id, name) : nullptr;
	return window != nullptr ? std::optional{*window} : std::nullopt;
}

std::optional<restore::SavedSession> ended_session() {
	std::optional<std::string> text = fs::read_text_file(state_file(config::session_file));
	if (!text.has_value()) {
		return std::nullopt;
	}
	std::expected<restore::SavedSession, std::string> session = restore::from_json(*text);
	return session.has_value() ? std::optional{std::move(*session)} : std::nullopt;
}

// A window that is not maximized, fullscreen or minimized, at `box`.
bool stands_at(const std::optional<restore::SavedToplevel> &window, const wlr_box &box) {
	return window.has_value() && window->window.box == box
		&& window->window.mode == WindowMode::normal && !window->window.minimized;
}

std::vector<std::string> client_args(const char *title, const char *name,
		std::vector<std::string> more = {}) {
	std::vector<std::string> args{"--app-id", app_id, "--title", title, "--name", name};
	args.insert(args.end(), more.begin(), more.end());
	return args;
}

// The first run: a new session, a window moved twice, the session's end.

Result the_app_launches() {
	check(launched.start_client("CANVAS_SESSION_CLIENT", client_args(main_title, main_name)),
		"the session client started with no session id");
	return after(300);
}

Result the_compositor_makes_a_session() {
	if (auto wait = wait_for(!created_id(launched.said()).empty()
			&& titled(main_title) != nullptr)) {
		return *wait;
	}
	session_id = created_id(launched.said());
	check(session_id.size() == session_id_length,
		std::format("the app is told the session it was created under ({})", session_id));
	check(!launched.said_line("restored") && !launched.said_line("toplevel-restored"),
		"a session with no id is created, not restored");
	titled(main_title)->move(first_x, first_y);
	return after(200);
}

Result the_box_is_kept_while_it_runs() {
	View *view = titled(main_title);
	if (view == nullptr) {
		check(false, "the window is still there");
		return finish();
	}
	if (auto wait = wait_for(stands_at(kept_window(main_name), view->content_box()),
			{.budget_ms = keep_budget_ms})) {
		return *wait;
	}
	wlr_box box = view->content_box();
	check(box.x == first_x && box.y == first_y, "the window was moved");
	check(stands_at(kept_window(main_name), box),
		"app-sessions.json keeps the window under its name at the box it was moved to");
	view->move(last_x, last_y);
	last_box = view->content_box();
	return after(100);
}

// Before the keeping timer is due again: the end of the session writes the
// box the window moved to since.
Result the_session_ends() {
	return quit_by_msg();
}

void check_the_session_ended_with_the_window() {
	check(stands_at(kept_window(main_name), last_box),
		"app-sessions.json holds the window at the box it ended at");
	std::optional<restore::SavedSession> ended = ended_session();
	check(ended.has_value() && ended->windows.size() == 1, "session.json lists the one window");
	if (ended.has_value() && ended->windows.size() == 1) {
		check(ended->windows[0].app_id == app_id && ended->windows[0].title == main_title
				&& ended->windows[0].box == last_box,
			"by its app id and title, at the box app-sessions.json holds");
	}
}

// The second run: a login that reopens the app through its desktop entry.

void write_the_entry() {
	std::string applications = std::string(std::getenv("XDG_DATA_HOME")) + "/applications";
	mkdir_p(applications);
	login_log = scratch() + "/login.log";
	// The app is the compositor's child, so its stdout goes where the scenario
	// reads it by the entry's own command.
	std::string recorder = scratch() + "/record-stdout";
	write_script(recorder, "#!/bin/sh\nout=$1\nshift\nexec \"$@\" >> \"$out\"\n");
	std::string command = std::format("{} {} {}", recorder, login_log,
		std::getenv("CANVAS_SESSION_CLIENT"));
	for (const std::string &arg : client_args(main_title, main_name,
			{"--session-id", session_id, "--restore", "--size", asked_size})) {
		command += " " + arg;
	}
	write_file(std::format("{}/{}.desktop", applications, app_id),
		std::format("[Desktop Entry]\nType=Application\nName={}\nExec={}\n", app_id, command));
}

bool login_said(std::string_view line) {
	return has_line(read_text(login_log), line);
}

Result the_login_reopens_the_app() {
	View *view = titled(main_title);
	// The restore is over once the window that took the last place has mapped.
	if (auto wait = wait_for(view != nullptr && !view->restored.has_value()
			&& login_said("toplevel-restored"), {.budget_ms = login_budget_ms})) {
		return *wait;
	}
	check(server->session_keeper.brought_back().has_value(),
		"the login brought back the session the last one ended with");
	check(login_said("restored") && !login_said("created"),
		"the app is told its session is restored, not created");
	check(login_said("toplevel-restored"), "and its window is told it is restored");
	if (view == nullptr) {
		return finish();
	}
	wlr_box box = view->content_box();
	check(box == last_box,
		std::format("the window is at the box its name holds ({},{} {}x{})", box.x, box.y,
			box.width, box.height));
	check(box.width == last_box.width && box.height == last_box.height,
		std::format("at the saved size, not the {} the app asked for", asked_size));
	check(stands_at(kept_window(main_name), box), "as app-sessions.json holds it");
	check(taker.start_client("CANVAS_SESSION_CLIENT",
			client_args(second_title, second_name, {"--session-id", session_id})),
		"a second instance of the app started with the session id");
	return after(300);
}

Result the_second_instance_takes_the_session() {
	if (auto wait = wait_for(taker.said_line("restored") && login_said("replaced")
			&& titled(second_title) != nullptr)) {
		return *wait;
	}
	check(taker.said_line("restored") && !taker.said_line("created"),
		"the newer instance is told its session is restored");
	check(login_said("replaced"), "the older one is told its session was replaced");
	check(!taker.said_line("toplevel-restored") && !login_said("created"),
		"nothing else was said of a session or a window");
	View *view = titled(main_title);
	check(view != nullptr && view->content_box() == last_box,
		"the replaced instance's window stays where it was");
	return after(200);
}

void check_the_session_has_both_windows() {
	std::optional<restore::SavedToplevel> main_window = kept_window(main_name);
	std::optional<restore::SavedToplevel> second_window = kept_window(second_name);
	check(stands_at(main_window, last_box),
		"app-sessions.json keeps the replaced instance's window as it was");
	check(second_window.has_value(),
		"and the window the newer instance named, in the same session");
}

// The third run: an ordinary launch, with nothing to restore at login.

void restore_nothing() {
	std::string directory = std::string(std::getenv("XDG_CONFIG_HOME")) + "/wayland-canvas";
	mkdir_p(directory);
	write_file(directory + "/canvas.conf", "[session]\nrestore = off\n");
}

Result the_app_asks_for_its_window_back() {
	check(ordinary.start_client("CANVAS_SESSION_CLIENT",
			client_args(main_title, main_name,
				{"--session-id", session_id, "--restore", "--size", asked_size})),
		"the session client started asking for its window back");
	return after(300);
}

Result it_opens_where_the_user_is_looking() {
	if (auto wait = wait_for(ordinary.said_line("toplevel-restored")
			&& titled(main_title) != nullptr)) {
		return *wait;
	}
	check(!server->session_keeper.brought_back().has_value(), "nothing is brought back at login");
	check(ordinary.said_line("restored") && !ordinary.said_line("created"),
		"the app is told its session is restored");
	View *view = titled(main_title);
	wlr_box box = view->content_box();
	check(box.width == last_box.width && box.height == last_box.height,
		std::format("the window has the saved size ({}x{}), not the {} asked for", box.width,
			box.height, asked_size));
	Rect frame = view->frame_rect();
	check(output().viewport().contains(frame.cx(), frame.cy()),
		"and opens where the screen is looking");
	check(!(box.x == last_box.x && box.y == last_box.y)
			&& !output().viewport().contains(last_x, last_y),
		"not at the saved box, which the screen does not show");
	return finish();
}

} // namespace

int main() {
	if (!begin("restoreprotocol", {"CANVAS_SESSION_CLIENT"})) {
		return 2;
	}
	// Before the first server starts: it reads the entries at start-up.
	scratch_env("XDG_DATA_HOME", "xdg-data");
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	options.own_session_files = true;

	int status = run(options, {
		{"the app launches", the_app_launches},
		{"the compositor makes a session", the_compositor_makes_a_session},
		{"the box is kept while it runs", the_box_is_kept_while_it_runs},
		{"the session ends", the_session_ends},
	});
	if (status == 2) {
		return 2;
	}
	check_the_session_ended_with_the_window();
	// Each run stands on the one before it.
	if (failures() != 0) {
		return 1;
	}

	write_the_entry();
	status = run(options, {
		{"the login reopens the app", the_login_reopens_the_app},
		{"the second instance takes the session", the_second_instance_takes_the_session},
		{"the session ends", the_session_ends},
	});
	if (status == 2) {
		return 2;
	}
	check_the_session_has_both_windows();
	if (failures() != 0) {
		return 1;
	}

	restore_nothing();
	return run(options, {
		{"the app asks for its window back", the_app_asks_for_its_window_back},
		{"it opens where the user is looking", it_opens_where_the_user_is_looking},
	});
}
