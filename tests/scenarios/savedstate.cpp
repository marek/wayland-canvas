// End-to-end scenario for the state a session ends with (docs/intents/workspace/
// restore-at-login.md): two windows on two desktops, one tiled and one
// maximized, Save now, the view looking away and coming back, and a log out.
// A move of the view alone, by a jump or an eased move, is kept in session.json
// once the screen's camera rests. The state is saved before any window is asked
// to close and stays as it was while they close: session.json lists both
// windows with their desktops and modes and the switch the log out gave after
// the tiled one has closed and the maximized one (a stopped foot, which never
// answers) has held the session up past the time a write of the changes would
// wait. Run with `plain`, the compositor does not own the session files, as a
// nested or headless run does not, and writes none: Save now is refused and no
// state directory appears.
#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <filesystem>
#include <format>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>
#include "canvas/desktop.h"
#include "core/config.h"
#include "core/fs.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/control.h"
#include "harness/devices.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "restore/saved_session.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr const char *tiled_title = "tiled";
constexpr const char *maximized_title = "maximized";

bool plain = false; // the run does not own the session files

pid_t stuck_pid = 0; // the maximized window's foot, stopped so it never answers
wlr_box tiled_box{}, restore_box{}; // where the two windows stood when the log out came

std::string state_file(const char *name) {
	return std::format("{}/{}/{}", std::getenv("XDG_STATE_HOME"), config::session_state_dir,
		name);
}

Desktop *desk(int number) {
	return server->canvas.desktops.by_number(number);
}

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
}

// The saved session a file holds, or why it does not read.
std::expected<restore::SavedSession, std::string> saved_state(const char *file) {
	std::optional<std::string> text = fs::read_text_file(state_file(file));
	if (!text.has_value()) {
		return std::unexpected(std::format("there is no {}", file));
	}
	return restore::from_json(*text);
}

const restore::SavedWindow *window_titled(const restore::SavedSession &state,
		std::string_view title) {
	for (const restore::SavedWindow &window : state.windows) {
		if (window.title == title) {
			return &window;
		}
	}
	return nullptr;
}

// What session.json holds of the session as the log out found it.
void check_ended_state() {
	std::expected<restore::SavedSession, std::string> read = saved_state(config::session_file);
	check(read.has_value(), read.has_value() ? "session.json reads back" : read.error());
	if (!read.has_value()) {
		return;
	}
	const restore::SavedSession &state = *read;
	check(state.reopen == std::optional<bool>{true}, "it carries the switch the log out gave");

	check(state.desktops.size() == 2,
		std::format("it lists both desktops ({})", state.desktops.size()));
	for (const restore::SavedDesktop &desktop : state.desktops) {
		check(desktop.tiling == (desktop.number == 1),
			std::format("Desktop {} is saved {}", desktop.number,
				desktop.tiling ? "tiled" : "not tiled"));
	}
	check(state.views.size() == 1 && state.views[0].output == output().wlr->name,
		"it lists the one screen's view by the screen's name");

	check(state.windows.size() == 2,
		std::format("it lists both windows ({})", state.windows.size()));
	const restore::SavedWindow *tiled = window_titled(state, tiled_title);
	const restore::SavedWindow *maximized = window_titled(state, maximized_title);
	check(tiled != nullptr && maximized != nullptr, "each by its title");
	if (tiled == nullptr || maximized == nullptr) {
		return;
	}
	check(&state.windows[0] == maximized, "the window opened last stands on top of the stack");
	check(tiled->app_id == "foot" && maximized->app_id == "foot", "named by their app id");
	check(tiled->mode == WindowMode::normal && !tiled->minimized,
		"the tiled window is saved in its own mode");
	check(tiled->seat.has_value() && tiled->seat->desktop == 1,
		"and in its seat on Desktop 1's board");
	check(tiled->box == tiled_box, "at its own box");
	check(tiled->process != maximized->process,
		"each a real process of its own, not one launch's two windows");
	check(maximized->mode == WindowMode::maximized && !maximized->minimized,
		"the other is saved maximized");
	check(!maximized->seat.has_value(), "with no seat, its desktop not tiled");
	check(maximized->box == restore_box, "at the box it restores to, not the one it fills");
	check(maximized->focused && !tiled->focused, "the focus is on the one that had it");
}

Result devices_and_a_tiled_window() {
	attach_pointer();
	attach_keyboard();
	open_window(tiled_title);
	return after(600);
}

Result tiling_goes_on() {
	if (auto wait = wait_for(titled(tiled_title) != nullptr)) {
		return *wait;
	}
	chord(KEY_T, mods::super);
	return after(900);
}

Result desktop_2_is_made() {
	if (auto wait = wait_for(desk(1)->tiling() && titled(tiled_title)->board_seat.has_value())) {
		return *wait;
	}
	chord(KEY_2, mods::super);
	return after(900);
}

Result the_second_window() {
	if (auto wait = wait_for(desk(2) != nullptr && settled())) {
		return *wait;
	}
	open_window(maximized_title);
	return after(600);
}

Result it_is_maximized() {
	if (auto wait = wait_for(titled(maximized_title) != nullptr)) {
		return *wait;
	}
	titled(maximized_title)->set_maximized(true);
	return after(900);
}

Result save_now_asked() {
	View *view = titled(maximized_title);
	if (auto wait = wait_for(view->mode == WindowMode::maximized && settled())) {
		return *wait;
	}
	run_msg("session.save", "", "save");
	return after(300);
}

Result save_now_answered() {
	if (auto wait = wait_for(command_done("save"))) {
		return *wait;
	}
	if (plain) {
		check(command_code("save") != 0 && command_err("save").find("no session files")
				!= std::string::npos,
			std::format("Save now is refused ({})", command_err("save")));
		check(!std::filesystem::exists(state_file("")), "and no state directory is made");
	} else {
		JsonAnswer answer(command_out("save"));
		check(command_code("save") == 0 && answer.object() != nullptr
				&& !member_string(answer.object(), "savedAt").empty(),
			std::format("Save now answers the time it saved ({})", command_out("save")));
		std::expected<restore::SavedSession, std::string> saved =
			saved_state(config::saved_session_file);
		check(saved.has_value() && saved->windows.size() == 2 && saved->desktops.size() == 2
				&& !saved->reopen.has_value(),
			saved.has_value() ? "saved-session.json lists both windows and both desktops"
				: saved.error());
	}
	run_msg("settings.get", "", "settings");
	return after(300);
}

Result settings_report() {
	if (auto wait = wait_for(command_done("settings"))) {
		return *wait;
	}
	JsonAnswer answer(command_out("settings"));
	JsonObject *section = answer.object() != nullptr
			&& json_object_has_member(answer.object(), "session")
		? json_object_get_object_member(answer.object(), "session") : nullptr;
	check(section != nullptr && json_object_has_member(section, "savedAt"),
		"the settings report carries the time of the last save in [session]");
	if (section != nullptr) {
		check(plain == (json_object_get_null_member(section, "savedAt") != 0),
			std::format("it is the time when a save happened and null when none did ({})",
				member_string(section, "savedAt")));
	}
	return after(300);
}

// The camera session.json holds for the one screen; none when it holds no view.
std::optional<Camera> kept_camera() {
	std::expected<restore::SavedSession, std::string> kept = saved_state(config::session_file);
	if (!kept.has_value() || kept->views.size() != 1) {
		return std::nullopt;
	}
	return kept->views[0].camera;
}

// Whether two cameras are one, to what the JSON keeps of a number.
bool same_view(const Camera &a, const Camera &b) {
	return std::abs(a.cx - b.cx) < 0.01 && std::abs(a.cy - b.cy) < 0.01
		&& std::abs(a.zoom - b.zoom) < 0.001;
}

Camera looked_from{}; // the view before the pan

// Every write the changes so far scheduled has been made.
Result the_kept_state_settles() {
	return plain ? after(0) : after(config::session_keep_interval_ms + 1000);
}

Result the_view_looks_away() {
	if (plain) {
		return after(0);
	}
	looked_from = output().camera.destination();
	std::optional<Camera> kept = kept_camera();
	check(kept.has_value() && same_view(*kept, looked_from),
		"the kept state holds the view the screen shows");
	chord(KEY_RIGHT, mods::super_alt);
	check(output().camera.destination() != looked_from, "Super+Alt+Right looked away");
	return after(config::session_keep_interval_ms + 1500);
}

Result the_pan_alone_is_kept() {
	if (plain) {
		return after(0);
	}
	std::optional<Camera> kept = kept_camera();
	check(kept.has_value() && same_view(*kept, output().camera.destination())
			&& !same_view(*kept, looked_from),
		"a pan changed nothing but the view, and session.json holds the new camera");
	// Double Super eases the camera back.
	tap(KEY_LEFTMETA);
	tap(KEY_LEFTMETA);
	return after(config::session_keep_interval_ms + 1500);
}

Result the_eased_move_is_kept() {
	if (plain) {
		return after(0);
	}
	check(same_view(output().camera.destination(), looked_from), "double Super came back");
	std::optional<Camera> kept = kept_camera();
	check(kept.has_value() && same_view(*kept, looked_from),
		"an eased move is kept once the camera rests");
	return after(300);
}

// The switch is on: the next login brings this state back.
Result a_window_that_never_answers() {
	View *tiled = titled(tiled_title);
	View *maximized = titled(maximized_title);
	tiled_box = tiled->content_box();
	restore_box = maximized->saved;
	check(!wlr_box_empty(&restore_box), "the maximized window kept the box it restores to");
	stuck_pid = maximized->client_pid();
	check(stuck_pid > 0 && kill(stuck_pid, SIGSTOP) == 0, "its client was stopped");
	run_msg("logout", R"({"reopen":true})", "logout");
	// Past the close wait, and past the time a write of the changes waits.
	return after(std::max(config::quit_close_wait_ms, config::session_keep_interval_ms) + 1500);
}

Result the_state_stayed_as_it_was() {
	check(command_code("logout") == 0 && command_out("logout") == "true",
		std::format("logout answered true ('{}')", command_out("logout")));
	check(titled(tiled_title) == nullptr, "the window that answers closed");
	check(titled(maximized_title) != nullptr, "the stopped one is still open");
	if (plain) {
		check(!std::filesystem::exists(state_file("")), "a log out writes no file");
	} else {
		check_ended_state();
	}
	return quit_by_msg();
}

} // namespace

int main(int argc, char **argv) {
	plain = argc > 1 && std::strcmp(argv[1], "plain") == 0;
	if (!begin(plain ? "savedstate-plain" : "savedstate", {"WAYLAND_CANVAS_BIN"})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	options.own_session_files = !plain;
	return run(options, {
		{"devices and a tiled window", devices_and_a_tiled_window},
		{"tiling goes on", tiling_goes_on},
		{"desktop 2 is made", desktop_2_is_made},
		{"the second window", the_second_window},
		{"it is maximized", it_is_maximized},
		{"save now asked", save_now_asked},
		{"save now answered", save_now_answered},
		{"settings report", settings_report},
		{"the kept state settles", the_kept_state_settles},
		{"the view looks away", the_view_looks_away},
		{"the pan alone is kept", the_pan_alone_is_kept},
		{"the eased move is kept", the_eased_move_is_kept},
		{"a window that never answers", a_window_that_never_answers},
		{"the state stayed as it was", the_state_stayed_as_it_was},
	}, [] {
		if (stuck_pid > 0) {
			kill(stuck_pid, SIGKILL);
		}
		// The immediate quit that ended the run came after the log out and
		// changed nothing of what the session ended with.
		if (plain) {
			check(!std::filesystem::exists(state_file("")), "no file after the run either");
		} else {
			check_ended_state();
		}
	});
}
