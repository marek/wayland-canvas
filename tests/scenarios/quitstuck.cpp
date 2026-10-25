// End-to-end scenario for a quit that a window holds up (docs/intents/input/
// keyboard-and-pointer.md): the second press of Super+Shift+E asks every
// window to close, a window that does not answer (a stopped foot) stays, the
// session runs on and a hint counts the windows still open, and a further
// press quits at once.
#include <csignal>
#include <format>
#include <linux/input-event-codes.h>
#include <sys/types.h>
#include "core/config.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/devices.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr int exit_budget_ms = 8000;

pid_t stuck_pid = 0; // the foot that is stopped and so never answers the close

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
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
	if (!begin("quitstuck", {})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"devices and windows", devices_and_windows},
		{"stop one window", stop_one_window},
		{"first press", first_press},
		{"the second press", the_second_press},
		{"the stopped window stays", the_stopped_window_stays},
	}, [] {
		if (stuck_pid > 0) {
			kill(stuck_pid, SIGKILL);
		}
	});
}
