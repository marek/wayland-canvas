// End-to-end scenario for a quit that a window holds up (docs/intents/input/
// keyboard-and-pointer.md): a window that does not answer (a stopped foot)
// stays, the session runs on and a hint counts the windows still open. A log
// out that carries a switch for the next login saves the state, and when the
// hint lapses with the window still open the state is kept current again and
// the switch is gone from the file (docs/intents/workspace/restore-at-login.md).
// Then the second press of Super+Shift+E asks every window to close, the same
// window stays, and a further press quits at once.
#include <csignal>
#include <cstdlib>
#include <expected>
#include <format>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include <sys/types.h>
#include "core/config.h"
#include "core/fs.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/control.h"
#include "harness/devices.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "restore/saved_session.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr int exit_budget_ms = 8000;

pid_t stuck_pid = 0; // the foot that is stopped and so never answers the close

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
}

// What session.json holds, or why it does not read.
std::expected<restore::SavedSession, std::string> saved_state() {
	std::optional<std::string> text = fs::read_text_file(std::format("{}/{}/{}",
		std::getenv("XDG_STATE_HOME"), config::session_state_dir, config::session_file));
	if (!text.has_value()) {
		return std::unexpected(std::string{"there is no session.json"});
	}
	return restore::from_json(*text);
}

void press_quit() {
	chord(KEY_E, mods::super_shift);
}

Result devices_and_windows() {
	attach_pointer();
	attach_keyboard();
	open_window("stuck");
	open_window("goes");
	return after(600);
}

Result stop_one_window() {
	if (auto wait = wait_for(titled("stuck") != nullptr && titled("goes") != nullptr)) {
		return *wait;
	}
	stuck_pid = titled("stuck")->client_pid();
	check(stuck_pid > 0 && kill(stuck_pid, SIGSTOP) == 0, "the window \"stuck\" was stopped");
	return after(300);
}

// The switch for the next login is on.
Result logout_asked() {
	run_msg("logout", R"({"reopen":true})", "logout");
	return after(config::quit_close_wait_ms + 1500);
}

Result the_window_stays_and_the_hint_lapses() {
	check(command_code("logout") == 0 && command_out("logout") == "true",
		std::format("logout answered true ('{}')", command_out("logout")));
	check(titled("goes") == nullptr && titled("stuck") != nullptr,
		"the window that answers closed and the stopped one is still open");
	check(server->hint.text() == "1 window is still open. Log out again to quit now.",
		std::format("a hint counts it ('{}')", server->hint.text()));
	std::expected<restore::SavedSession, std::string> asked = saved_state();
	check(asked.has_value() && asked->windows.size() == 2
			&& asked->reopen == std::optional<bool>{true},
		asked.has_value() ? "session.json holds both windows and the switch, as the ask found them"
			: asked.error());
	// The hint lapses, and a write of the changes comes a keep interval later.
	return after(config::quit_confirm_ms + config::session_keep_interval_ms + 1500);
}

Result the_state_is_current_again() {
	check(server->hint.text().empty(), "the hint lapsed");
	std::expected<restore::SavedSession, std::string> kept = saved_state();
	check(kept.has_value() && kept->windows.size() == 1 && kept->windows[0].title == "stuck",
		kept.has_value() ? "a log out that did not complete leaves the state kept current: "
			"only the window still open is in session.json" : kept.error());
	check(kept.has_value() && !kept->reopen.has_value(),
		"and the switch it gave is gone from the file");
	return after(300);
}

Result first_press() {
	press_quit();
	return after(300);
}

Result the_second_press() {
	check(server->hint.text() == "Press Super+Shift+E again to quit",
		std::format("the first press asked ('{}')", server->hint.text()));
	press_quit();
	return after(config::quit_close_wait_ms + 1500);
}

Result the_stopped_window_stays() {
	check(titled("goes") == nullptr, "the window that answers closed");
	check(titled("stuck") != nullptr, "the stopped window is still open, so the session runs on");
	check(server->hint.text() == "1 window is still open. Press Super+Shift+E again to quit now.",
		std::format("a hint counts it ('{}')", server->hint.text()));
	sequencer().end_is_coming();
	press_quit();
	if (auto wait = wait_for(false, {.budget_ms = exit_budget_ms})) {
		return *wait;
	}
	check(false, "one more press quit at once, with the window still open");
	return finish();
}

} // namespace

int main() {
	if (!begin("quitstuck", {"WAYLAND_CANVAS_BIN"})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	options.own_session_files = true;
	return run(options, {
		{"devices and windows", devices_and_windows},
		{"stop one window", stop_one_window},
		{"logout asked", logout_asked},
		{"the window stays and the hint lapses", the_window_stays_and_the_hint_lapses},
		{"the state is current again", the_state_is_current_again},
		{"first press", first_press},
		{"the second press", the_second_press},
		{"the stopped window stays", the_stopped_window_stays},
	}, [] {
		if (stuck_pid > 0) {
			kill(stuck_pid, SIGKILL);
		}
	});
}
