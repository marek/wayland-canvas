// End-to-end scenario for ending the session by its chord (docs/intents/input/
// keyboard-and-pointer.md): Super+Shift+E asks first - one press leaves the
// session running and names the chord in a hint, the hint goes by itself - and
// a second press within the moment asks every window to close, after which the
// compositor exits once none is left.
#include <format>
#include <linux/input-event-codes.h>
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

constexpr const char *asking = "Press Super+Shift+E again to quit";
constexpr int exit_budget_ms = 8000;

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
}

void press_quit() {
	chord(KEY_E, mods::super_shift);
}

Result devices_and_windows() {
	attach_pointer();
	attach_keyboard();
	open_window("first");
	open_window("second");
	return after(600);
}

Result windows_mapped_then_one_press() {
	if (auto wait = wait_for(titled("first") != nullptr && titled("second") != nullptr)) {
		return *wait;
	}
	check(true, "both foot windows mapped");
	press_quit();
	return after(300);
}

Result the_first_press_only_asks() {
	check(server->hint.text() == asking,
		std::format("one press names the chord in a hint ('{}')", server->hint.text()));
	check(titled("first") != nullptr && titled("second") != nullptr,
		"and the session runs on with both windows open");
	return after(config::quit_confirm_ms + 600);
}

Result the_hint_goes_by_itself() {
	check(server->hint.text().empty(),
		std::format("the hint went by itself ('{}')", server->hint.text()));
	press_quit();
	return after(300);
}

// The press after the hint went asks again rather than closing: the first
// press no longer counts.
Result a_late_press_asks_again() {
	check(server->hint.text() == asking && titled("first") != nullptr
			&& titled("second") != nullptr,
		"a press after the hint went asks again and closes nothing");
	return after(300);
}

// The second press within the moment: the windows are asked to close and the
// compositor exits as the last of them goes.
Result the_second_press_closes_and_quits() {
	sequencer().end_is_coming();
	press_quit();
	if (auto wait = wait_for(false, {.budget_ms = exit_budget_ms})) {
		return *wait;
	}
	check(false, "the compositor exited after the second press, once the windows closed");
	return finish();
}

} // namespace

int main() {
	if (!begin("quit", {})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"devices and windows", devices_and_windows},
		{"windows mapped, then one press", windows_mapped_then_one_press},
		{"the first press only asks", the_first_press_only_asks},
		{"the hint goes by itself", the_hint_goes_by_itself},
		{"a late press asks again", a_late_press_asks_again},
		{"the second press closes and quits", the_second_press_closes_and_quits},
	});
}
