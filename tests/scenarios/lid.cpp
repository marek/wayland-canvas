// End-to-end scenario for the lid, over logind's own interface: a stand-in
// logind owns org.freedesktop.login1 on a private system bus (see
// harness/bus.h; the machine's logind is never reached), and the compositor
// is told to watch it. The lid closed at start is read from the Manager's
// property; with the built-in panel the only screen nothing is parked; a
// screen plugged in then takes the panel out of the layout, and
// PropertiesChanged brings it back where it was. The stand-in holds back
// the answer to the sleep-delay Inhibit, which proves the compositor does
// not wait for it.
#include <csignal>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <string>
#include <string_view>
#include <unistd.h>
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/run.h"
#include "platform/output.h"

using namespace harness;

namespace {

Child logind; // the stand-in
long long started_ms = 0; // CLOCK_MONOTONIC when the first step ran
int panel_x = 0, panel_y = 0; // where the panel sat before the lid parked it
Output *panel = nullptr; // the built-in panel: the first output, renamed

long long monotonic_ms() {
	timespec now{};
	clock_gettime(CLOCK_MONOTONIC, &now);
	return static_cast<long long>(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
}

bool in_layout(const Output &output) {
	return wlr_output_layout_get(server->output_layout, output.wlr) != nullptr;
}

// The stand-in's report of when it was asked for the sleep delay.
long long inhibit_asked_ms() {
	std::string_view said = logind.said();
	std::size_t at = said.find("INHIBIT ");
	while (at != std::string_view::npos) {
		if (at == 0 || said[at - 1] == '\n') {
			char *end = nullptr;
			long long ms = std::strtoll(std::string(said.substr(at + 8)).c_str(), &end, 10);
			if (end != nullptr && end != std::string(said.substr(at + 8)).c_str()) {
				return ms;
			}
		}
		at = said.find("INHIBIT ", at + 1);
	}
	return -1;
}

Result devices_and_pid() {
	started_ms = monotonic_ms();
	attach_keyboard();
	attach_pointer();
	check(logind.said_line(std::format("SESSION {}", getpid())),
		"the compositor asked logind for its own session");
	long long asked = inhibit_asked_ms();
	check(asked >= 0, "the compositor asked logind for a sleep delay");
	check(asked >= 0 && started_ms - asked < 1000,
		std::format("the compositor ran on while the sleep delay was unanswered ({} ms in)",
			started_ms - asked));
	check(!logind.said_line("INHIBIT replied"),
		"the sleep delay was still unanswered when the compositor's steps began");
	return after(200);
}

Result lid_read_at_start() {
	check(server->output_power.lid_closed(), "the lid closed at start is read from logind");
	panel = &output();
	// Headless outputs are not named for a panel: the name changes between
	// the output's global going and coming back.
	wlr_output_destroy_global(panel->wlr);
	wlr_output_set_name(panel->wlr, "eDP-1");
	wlr_output_create_global(panel->wlr, server->display);
	panel_x = panel->lx;
	panel_y = panel->ly;
	server->output_power.outputs_changed();
	check(!panel->parked() && panel->wlr->enabled && in_layout(*panel),
		"a closed lid with the panel the only screen takes nothing out");
	check(add_output(1024, 768) != nullptr, "an external screen was plugged in");
	return after(300);
}

Result panel_parks_for_the_new_screen() {
	if (auto wait = wait_for(server->outputs.size() == 2 && settled())) {
		return *wait;
	}
	Output &external = *server->outputs.back();
	check(panel->parked() && !panel->wlr->enabled && !in_layout(*panel),
		"the closed lid takes the panel out of the layout once another screen is there");
	check(!external.off() && in_layout(external), "the external screen shows the canvas");
	move_to(external.lx + 100, external.ly + 100);
	check(server->outputs.under_cursor() == &external, "the pointer is on the external screen");
	return after(0);
}

Result lid_opens() {
	logind.signal(SIGUSR2);
	return after(300);
}

Result panel_returns() {
	if (auto wait = wait_for(logind.said_line("LID open"))) {
		return *wait;
	}
	if (auto wait = wait_for(!panel->parked() && settled())) {
		return *wait;
	}
	check(!server->output_power.lid_closed(), "the Manager's PropertiesChanged said the lid is open");
	check(panel->wlr->enabled && in_layout(*panel), "the panel is on and in the layout again");
	check(panel->lx == panel_x && panel->ly == panel_y, std::format(
		"the panel came back where it was ({}, {}; it sat at {}, {})",
		panel->lx, panel->ly, panel_x, panel_y));
	return after(0);
}

Result lid_closes_again() {
	logind.signal(SIGUSR1);
	return after(300);
}

Result panel_parks_again() {
	if (auto wait = wait_for(logind.count("LID closed") >= 1 && panel->parked())) {
		return *wait;
	}
	check(server->output_power.lid_closed(), "PropertiesChanged said the lid is closed");
	check(!in_layout(*panel) && in_layout(*server->outputs.back()),
		"the panel left the layout again and the external screen stayed");
	return after(1200);
}

Result the_delay_is_granted() {
	if (auto wait = wait_for(logind.said_line("INHIBIT replied"))) {
		return *wait;
	}
	check(panel->parked(), "the late grant of the sleep delay changed nothing");
	return finish();
}

} // namespace

int main() {
	if (!begin("lid", {"WAYLAND_CANVAS_BIN", "CANVAS_LOGIND_STANDIN"})) {
		return 2;
	}
	if (!start_private_buses(tmp_root() + "/sb")) {
		return 2;
	}
	// Before the compositor starts: it asks logind for its session at start.
	if (!logind.start_client("CANVAS_LOGIND_STANDIN", {"--lid-closed"})
			|| !logind.prints("READY", 5000)) {
		std::fprintf(stderr, "lid: the logind stand-in did not start: %s\n",
			logind.since(0).c_str());
		stop_private_buses();
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	options.watch_logind = true;
	int status = run(options, {
		{"devices and pid", devices_and_pid},
		{"lid read at start", lid_read_at_start},
		{"panel parks for the new screen", panel_parks_for_the_new_screen},
		{"lid opens", lid_opens},
		{"panel returns", panel_returns},
		{"lid closes again", lid_closes_again},
		{"panel parks again", panel_parks_again},
		{"the delay is granted", the_delay_is_granted},
	});
	stop_private_buses();
	return status;
}
