// End-to-end scenario for the screens: they turn off when idle and come back at
// the first input (the idle countdown shortened the way the lock scenario
// shortens its own, by calling idle_elapsed()), an idle inhibitor holds them
// on, a wlr-output-power-management client turns them off and on beside the
// idle policy, a plugged-in screen starts on a desktop of its own, the closed
// lid's panel leaves the layout and returns, a wlr-output-management client
// configures them, and a screenshot is encoded off the loop. The lid decision
// for connector names is in the unit test, and lid.cpp drives it over logind's
// interface; a headless output is no built-in panel, so this scenario drives
// the panel's park through the output itself. Writes only under $CANVAS_TMP;
// the machine's logind is never spoken to.
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <linux/input-event-codes.h>
#include <string>
#include "canvas/camera.h"
#include "canvas/desktop.h"
#include "core/config.h"
#include "core/process.h"
#include "core/server.h"
#include "core/settings.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/run.h"
#include "platform/output.h"
#include "platform/output_power_rules.h"
#include "windows/view.h"

using namespace harness;
using output_power::Reason;

namespace {

Child locker; // the scenarios' locker: a locked session, and an idle inhibitor
Child power_client; // wlopm's part: turns outputs off and on over the protocol
Child config_client; // wlr-randr's part: applies configurations over wlr-output-management
Output *second = nullptr; // the output plugged in during the run
std::string pictures_dir; // every shot lands here
std::size_t heard_before = 0; // what the power client had said before a step
std::size_t config_heard = 0; // the same for the configuration client
Camera camera_before[2]; // each output's camera before a configuration
wlr_box desktop_before{}; // the second screen's desktop frame before it
int mode_w = 0, mode_h = 0; // the first output's mode before it went off

bool every_output(bool (*test)(const Output &)) {
	return !server->outputs.empty() && std::ranges::all_of(server->outputs,
		[&](const std::unique_ptr<Output> &output) { return test(*output); });
}

bool all_on() {
	return every_output([](const Output &output) { return !output.off() && output.wlr->enabled; });
}

bool all_off() {
	return every_output([](const Output &output) { return output.off() && !output.wlr->enabled; });
}

bool in_layout(const Output &output) {
	return wlr_output_layout_get(server->output_layout, output.wlr) != nullptr;
}

Result devices_and_window() {
	attach_keyboard();
	attach_pointer();
	spawn("foot -T screens sh -c 'echo screens scenario; exec sleep 600'");
	return after(500);
}

Result idle_countdown() {
	if (auto wait = wait_for(first_mapped_view() != nullptr && settled())) {
		return *wait;
	}
	OutputPower &power = server->output_power;
	check(server->conf.resolved.screen_off_idle_minutes == settings::screen_off_idle.fallback,
		"canvas.conf starts with the default screen-off time");
	check(power.idle_delay_ms() == settings::screen_off_idle.fallback * 60 * 1000,
		"the countdown runs the configured minutes");
	check(power.idle_armed(), "the idle countdown is running");
	check(all_on(), "every screen starts on");
	mode_w = output().wlr->width;
	mode_h = output().wlr->height;
	power.idle_elapsed();
	check(all_off(), "the idle timeout turned every output off");
	check(std::ranges::all_of(server->outputs, [](const std::unique_ptr<Output> &output) {
		return output->held_off_by(Reason::idle) && in_layout(*output);
	}), "an output the idle policy turned off stays in the layout");
	check(!power.idle_armed(), "with every screen off the countdown stands down");
	shot("off"); // a grim of a dark output must end, not hang
	return after(500);
}

Result a_dark_output_cannot_be_captured() {
	check(!file_exists(shot_path("off")), "a screenshot of an output that is off fails cleanly");
	tap(KEY_LEFTSHIFT);
	return after(300);
}

Result input_wakes_them() {
	check(all_on(), "a key turned every output back on");
	check(mode_w > 0 && output().wlr->width == mode_w && output().wlr->height == mode_h,
		"an output comes back with the mode it had");
	check(server->output_power.idle_armed(), "the countdown runs again after the wake");
	return after(0);
}

Result locked_session_idles_sooner() {
	check(locker.start_client("CANVAS_LOCK_CLIENT"), "the scenarios' locker started");
	return after(600);
}

Result locked_delay() {
	if (auto wait = wait_for(locker.count("DRAWN") > 0)) {
		return *wait;
	}
	check(server->lock.locked(), "the session is locked");
	check(server->output_power.idle_delay_ms() == config::screen_off_locked_ms,
		"a locked session turns the screens off after the short time");
	server->output_power.idle_elapsed();
	check(all_off(), "the screens went off while locked");
	tap(KEY_LEFTSHIFT);
	return after(300);
}

Result locked_wake() {
	check(all_on(), "a key turned the screens on while locked");
	locker.signal(SIGUSR1); // unlocks and exits
	return after(800);
}

Result unlocked_again() {
	if (auto wait = wait_for(!server->lock.locked())) {
		return *wait;
	}
	check(server->output_power.idle_delay_ms() == 10 * 60 * 1000,
		"an unlocked session is back on the configured time");
	check(locker.start_client("CANVAS_LOCK_CLIENT", {"--inhibit-idle"}),
		"a locker holding an idle inhibitor started");
	return after(800);
}

Result inhibitor_holds_them_on() {
	if (auto wait = wait_for(locker.count("DRAWN") > 0)) {
		return *wait;
	}
	check(!server->output_power.idle_armed(), "an idle inhibitor stops the countdown");
	server->output_power.idle_elapsed();
	check(all_on(), "an idle timeout that fires anyway turns nothing off while it holds");
	locker.signal(SIGUSR1);
	return after(800);
}

Result inhibitor_gone() {
	if (auto wait = wait_for(!server->lock.locked())) {
		return *wait;
	}
	check(server->output_power.idle_armed(), "the countdown runs again once the inhibitor is gone");
	locker.stop();
	return after(200);
}

Result client_starts() {
	check(power_client.start_client("CANVAS_OUTPUT_POWER_CLIENT"),
		"the output power client started");
	return after(500);
}

Result client_turns_off_on_request() {
	std::string name = output().wlr->name;
	if (auto wait = wait_for(power_client.count("MODE") > 0)) {
		return *wait;
	}
	check(power_client.said_line(std::format("MODE {} on", name)),
		"a new control reports the output on");
	heard_before = power_client.said().size();
	power_client.signal(SIGUSR1);
	return after(500);
}

Result client_turns_off() {
	std::string name = output().wlr->name;
	check(all_off(), "the client turned the output off");
	check(output().held_off_by(Reason::client), "the client's off is the client's reason");
	check(power_client.said_line(std::format("MODE {} off", name), heard_before),
		"the client heard the output went off");
	tap(KEY_LEFTSHIFT);
	return after(300);
}

Result input_leaves_a_client_off() {
	check(all_off(), "input does not turn on what a client turned off");
	heard_before = power_client.said().size();
	power_client.signal(SIGUSR2);
	return after(500);
}

Result client_turns_on() {
	std::string name = output().wlr->name;
	check(all_on(), "the client turned the output on");
	check(power_client.said_line(std::format("MODE {} on", name), heard_before),
		"the client heard the output came on");
	// The idle policy's off, then a client's on: a wake-up ends both.
	server->output_power.idle_elapsed();
	check(all_off(), "the idle policy turned the output off again");
	power_client.signal(SIGUSR1);
	return after(300);
}

Result both_reasons_hold() {
	check(output().held_off_by(Reason::idle) && output().held_off_by(Reason::client),
		"the idle policy and a client both hold the output off");
	tap(KEY_LEFTSHIFT);
	return after(300);
}

Result input_ends_only_the_idle_reason() {
	check(output().off() && !output().held_off_by(Reason::idle)
			&& output().held_off_by(Reason::client),
		"input ended the idle reason and left the client's");
	power_client.signal(SIGUSR2);
	return after(500);
}

Result client_on_ends_it() {
	check(all_on(), "the client's on turned the output on");
	power_client.stop();
	return after(200);
}

Result plug_a_screen() {
	check(add_output(1024, 768) != nullptr, "a second headless output was plugged in");
	return after(300);
}

Result second_has_a_desktop() {
	if (auto wait = wait_for(server->outputs.size() == 2 && settled())) {
		return *wait;
	}
	second = server->outputs.back().get();
	Desktops &desktops = server->canvas.desktops;
	check(desktops.size() == 2, std::format("the second screen made a desktop ({} in all)",
		desktops.size()));
	Desktop *own = desktops.by_number(2);
	check(own != nullptr, "the new desktop took the smallest unused number");
	if (own != nullptr) {
		const wlr_box &frame = own->frame();
		check(frame.x == second->lx && frame.y == second->ly && frame.width == second->width
				&& frame.height == second->height,
			"the desktop sits at the output's layout box");
		check(desktops.best_overlap(second->viewport()) == own,
			"the second screen looks at the new desktop");
	}
	check(desktops.best_overlap(output().viewport()) == desktops.by_number(1),
		"the first screen still looks at desktop 1");
	return after(0);
}

Result lid_without_a_panel() {
	server->output_power.lid_changed(true);
	check(!second->parked() && !output().parked(),
		"a closed lid takes nothing out when no output is a built-in panel");
	server->output_power.lid_changed(false);
	return after(0);
}

Result panel_leaves_the_layout() {
	int lx = second->lx, ly = second->ly;
	second->set_off(Reason::lid, true);
	check(second->parked() && !second->wlr->enabled, "a parked panel is off");
	check(!in_layout(*second) && in_layout(output()), "the parked panel left the layout");
	check(output().lx == 0 && output().ly == 0, "the other screen kept its place");
	move_to(screen_w + 100, 100);
	check(server->outputs.under_cursor() == &output(),
		"the pointer cannot wander onto the parked panel");
	move_to(100, 100);
	second->set_off(Reason::lid, false);
	check(!second->off() && second->wlr->enabled, "the panel is on again");
	check(in_layout(*second) && second->lx == lx && second->ly == ly,
		"the panel came back where it was");
	return after(300);
}

Result config_client_starts() {
	write_file(scratch() + "/config-script.txt",
		"apply HEADLESS-2 scale=2 x=1300 y=40\n"
		"apply HEADLESS-2 enabled=0\n"
		"apply HEADLESS-2 enabled=1\n"
		"test * enabled=0\n"
		"test HEADLESS-2 scale=1\n"
		"apply HEADLESS-2 size=800x600\n");
	check(config_client.start_client("CANVAS_OUTPUT_CONFIG_CLIENT",
			{scratch() + "/config-script.txt"}), "the output configuration client started");
	return after(500);
}

Result config_client_is_told() {
	if (auto wait = wait_for(config_client.count("READY") > 0
			&& config_client.count("HEAD HEADLESS-2") > 0)) {
		return *wait;
	}
	check(config_client.said_line("HEAD HEADLESS-1 enabled=1 x=0 y=0 scale=1.00 size=1280x720"),
		"a new client is told the first screen");
	check(config_client.said_line("HEAD HEADLESS-2 enabled=1 x=1280 y=0 scale=1.00 size=1024x768"),
		"a new client is told the second screen");
	config_heard = config_client.said().size();
	server->output_power.idle_elapsed();
	return after(500);
}

Result config_reports_idle_off() {
	check(config_client.said_line("HEAD HEADLESS-1 enabled=0 x=0 y=0 scale=1.00 size=1280x720",
			config_heard), "the idle policy turning a screen off is reported");
	config_heard = config_client.said().size();
	tap(KEY_LEFTSHIFT);
	return after(500);
}

Result config_reports_wake() {
	check(config_client.said_line("HEAD HEADLESS-1 enabled=1 x=0 y=0 scale=1.00 size=1280x720",
			config_heard), "the wake-up is reported");
	camera_before[0] = output().camera.destination();
	camera_before[1] = second->camera.destination();
	desktop_before = server->canvas.desktops.by_number(2)->frame();
	config_heard = config_client.said().size();
	config_client.signal(SIGUSR1); // scale 2, moved
	return after(500);
}

Result scale_and_position_applied() {
	check(config_client.said_line("RESULT apply HEADLESS-2 succeeded", config_heard),
		"the scale and position were applied");
	check(second->wlr->scale == 2.0f && second->width == 512 && second->height == 384,
		"the output takes the scale: its logical size follows");
	check(second->lx == 1300 && second->ly == 40, "the output moved in the layout");
	Camera now = second->camera.destination();
	check(now.cx == camera_before[1].cx && now.cy == camera_before[1].cy
			&& now.zoom == camera_before[1].zoom,
		"a new position and scale move no camera");
	Camera first = output().camera.destination();
	check(first.cx == camera_before[0].cx && first.cy == camera_before[0].cy,
		"the other screen's camera did not move");
	const wlr_box &frame = server->canvas.desktops.by_number(2)->frame();
	check(frame.x == desktop_before.x && frame.y == desktop_before.y
			&& frame.width == desktop_before.width && frame.height == desktop_before.height,
		"a scale change keeps the desktops' frames");
	check(config_client.said_line("HEAD HEADLESS-2 enabled=1 x=1300 y=40 scale=2.00 size=1024x768",
			config_heard), "the new configuration is reported");
	config_heard = config_client.said().size();
	config_client.signal(SIGUSR1); // disable
	return after(500);
}

Result configuration_disables() {
	check(config_client.said_line("RESULT apply HEADLESS-2 succeeded", config_heard),
		"disabling was applied");
	check(second->held_off_by(Reason::config) && !second->wlr->enabled && !in_layout(*second),
		"a disabled output is off for the configuration's reason and out of the layout");
	check(!output().off() && in_layout(output()), "the other screen stayed on");
	check(config_client.said_line("HEAD HEADLESS-2 enabled=0 x=1300 y=40 scale=2.00 size=1024x768",
			config_heard), "the disabled output is reported");
	config_heard = config_client.said().size();
	config_client.signal(SIGUSR1); // enable
	return after(500);
}

Result configuration_enables() {
	check(config_client.said_line("RESULT apply HEADLESS-2 succeeded", config_heard),
		"enabling was applied");
	check(!second->off() && second->wlr->enabled, std::format(
		"the enabled output is on again (off {}, enabled {})", second->off(), second->wlr->enabled));
	check(in_layout(*second), "the enabled output is in the layout");
	check(second->lx == 1300 && second->ly == 40, std::format(
		"the enabled output is back where it was ({}, {})", second->lx, second->ly));
	check(second->wlr->scale == 2.0f, std::format(
		"the enabled output keeps its scale ({})", second->wlr->scale));
	config_heard = config_client.said().size();
	config_client.signal(SIGUSR1); // a test that leaves no screen
	return after(500);
}

Result a_failing_test_is_answered() {
	check(config_client.said_line("RESULT test * failed", config_heard),
		"a configuration that leaves no screen is answered as failed");
	check(all_on(), "a failed test changed nothing");
	config_heard = config_client.said().size();
	config_client.signal(SIGUSR1); // a test that works
	return after(500);
}

Result a_test_applies_nothing() {
	check(config_client.said_line("RESULT test HEADLESS-2 succeeded", config_heard),
		"a configuration that works is answered as succeeded");
	check(second->wlr->scale == 2.0f, "a test applies nothing");
	config_heard = config_client.said().size();
	config_client.signal(SIGUSR1); // a custom mode
	return after(500);
}

Result custom_mode_applied() {
	check(config_client.said_line("RESULT apply HEADLESS-2 succeeded", config_heard),
		"the custom mode was applied");
	check(second->wlr->width == 800 && second->wlr->height == 600
			&& second->width == 400 && second->height == 300,
		"the output takes the custom mode at its scale");
	config_client.stop();
	return after(200);
}

Result shot_mid_animation() {
	chord(KEY_2, mods::super); // the camera eases to desktop 2
	chord(KEY_SYSRQ, mods::shift); // shot-screen
	check(server->capture_ui.shots_pending() == 1,
		"the shot is still being encoded when the key handler returns");
	return after(100);
}

Result shot_written() {
	if (auto wait = wait_for(server->capture_ui.shots_pending() == 0)) {
		return *wait;
	}
	std::error_code error;
	int files = 0;
	std::string png;
	for (const auto &entry : std::filesystem::directory_iterator(pictures_dir + "/Screenshots", error)) {
		files++;
		png = read_text(entry.path().string());
	}
	check(files == 1, std::format("the worker wrote the shot ({} files)", files));
	check(png.starts_with("\x89PNG"), "the file is a PNG");
	return finish();
}

} // namespace

int main() {
	if (!begin("outputs", {"WAYLAND_CANVAS_BIN", "CANVAS_LOCK_CLIENT",
			"CANVAS_OUTPUT_POWER_CLIENT", "CANVAS_OUTPUT_CONFIG_CLIENT"})) {
		return 2;
	}
	// Nothing touches the real Pictures, and a headless run is no login: a
	// stub systemctl keeps the machine's user manager out of it.
	pictures_dir = scratch_dir("pictures");
	write_file(scratch_dir("xdg-config") + "/user-dirs.dirs",
		std::format("XDG_PICTURES_DIR=\"{}\"\n", pictures_dir));
	std::string stubs = scratch_dir("bin");
	write_script(stubs + "/systemctl", "#!/usr/bin/env bash\nexit 0\n");
	put_first_on_path(stubs);
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	return run(options, {
		{"devices and window", devices_and_window},
		{"idle countdown", idle_countdown},
		{"a dark output cannot be captured", a_dark_output_cannot_be_captured},
		{"input wakes them", input_wakes_them},
		{"locked session idles sooner", locked_session_idles_sooner},
		{"locked delay", locked_delay},
		{"locked wake", locked_wake},
		{"unlocked again", unlocked_again},
		{"inhibitor holds them on", inhibitor_holds_them_on},
		{"inhibitor gone", inhibitor_gone},
		{"client starts", client_starts},
		{"client turns off on request", client_turns_off_on_request},
		{"client turns off", client_turns_off},
		{"input leaves a client off", input_leaves_a_client_off},
		{"client turns on", client_turns_on},
		{"both reasons hold", both_reasons_hold},
		{"input ends only the idle reason", input_ends_only_the_idle_reason},
		{"client on ends it", client_on_ends_it},
		{"plug a screen", plug_a_screen},
		{"second has a desktop", second_has_a_desktop},
		{"lid without a panel", lid_without_a_panel},
		{"panel leaves the layout", panel_leaves_the_layout},
		{"config client starts", config_client_starts},
		{"config client is told", config_client_is_told},
		{"config reports idle off", config_reports_idle_off},
		{"config reports wake", config_reports_wake},
		{"scale and position applied", scale_and_position_applied},
		{"configuration disables", configuration_disables},
		{"configuration enables", configuration_enables},
		{"a failing test is answered", a_failing_test_is_answered},
		{"a test applies nothing", a_test_applies_nothing},
		{"custom mode applied", custom_mode_applied},
		{"shot mid animation", shot_mid_animation},
		{"shot written", shot_written},
	});
}
