// End-to-end protocols scenario (docs/intents/platform/protocols.md): the
// tests' own clients (tests/clients/seat-client.c and its kin) report what
// reaches them through the protocols a desktop session leans on beyond
// xdg-shell. Keyboard-shortcuts inhibition: a window that asked keeps Super+T,
// a window that did not loses it, only the VT switch stays the compositor's.
#include <array>
#include <cstdlib>
#include <format>
#include <linux/input-event-codes.h>
#include <string>
#include <string_view>
#include "canvas/desktop.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/view.h"

using namespace harness;

namespace {

Child plain; // a window that did not ask for the shortcuts
Child holder; // a window that did

std::size_t said_before = 0;
std::size_t desktops_before = 0;

constexpr int mapping_budget_ms = 20'000;

bool any_tiling() {
	for (const Desktop &desktop : server->canvas.desktops.all()) {
		if (desktop.tiling()) {
			return true;
		}
	}
	return false;
}

// Whether the client was told of this key press: "KEY <code> pressed" since
// the mark.
bool saw_press(Child &c, uint32_t code, std::size_t from) {
	return c.said_line(std::format("KEY {} pressed", code), from);
}

Result devices_and_windows() {
	attach_keyboard();
	attach_pointer();
	check(plain.start_client("CANVAS_SEAT_CLIENT",
			{"--size=640x480", "--title=plain", "--colour=0x2060a0"}),
		"the plain seat client started");
	return after(500);
}

Result plain_mapped_then_the_holder() {
	if (auto wait = wait_for(titled("plain") != nullptr && plain.said_line("MAPPED 640x480"),
			{.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(titled("plain") != nullptr, "the plain window mapped");
	check(holder.start_client("CANVAS_SEAT_CLIENT",
			{"--size=300x200", "--title=holder", "--colour=0xa06020", "--inhibit"}),
		"the inhibiting seat client started");
	return after(500);
}

Result holder_mapped() {
	if (auto wait = wait_for(titled("holder") != nullptr && holder.said_line("INHIBIT ACTIVE")
			&& settled(), {.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(!holder.said_line("NO INHIBIT MANAGER"), "the compositor offers keyboard-shortcuts-inhibit");
	check(server->focus.focused_view() == titled("holder"), "the newest window has the keyboard");
	check(holder.said_line("INHIBIT ACTIVE"), "its inhibitor is active while it has the keyboard");
	check(!plain.said_line("INHIBIT ACTIVE"), "a window that never asked has none");
	desktops_before = server->canvas.desktops.size();
	said_before = holder.said().size();
	chord(KEY_T, mods::super);
	return after(400);
}

Result super_t_went_to_the_holder() {
	check(saw_press(holder, KEY_LEFTMETA, said_before) && saw_press(holder, KEY_T, said_before),
		std::format("the inhibiting window received Super and T ({})", holder.since(said_before)));
	check(server->canvas.desktops.size() == desktops_before && !any_tiling(),
		"and Super+T ran nothing: no desktop was pinned, tiling stayed off");
	// The VT chord is the one thing the compositor still takes: the window
	// sees the modifiers but never the function key.
	said_before = holder.said().size();
	chord(KEY_F2, std::array<uint32_t, 2>{KEY_LEFTCTRL, KEY_LEFTALT});
	return after(400);
}

Result the_vt_chord_was_the_compositors() {
	check(saw_press(holder, KEY_LEFTCTRL, said_before) && saw_press(holder, KEY_LEFTALT, said_before),
		std::format("Ctrl and Alt reached the inhibiting window ({})", holder.since(said_before)));
	check(!saw_press(holder, KEY_F2, said_before),
		"Ctrl+Alt+F2 did not: the VT switch is taken whatever a window asked");
	check(!holder.said_line(std::format("KEY {} released", KEY_F2), said_before),
		"nor did the release of the function key");
	// Another window takes the keyboard: the inhibitor stands down.
	View *other = titled("plain");
	if (other != nullptr) {
		Point p = on_screen(*other, 20, 20); // clear of the smaller window on top
		click(p.x, p.y);
	}
	return after(500);
}

Result the_inhibitor_stood_down() {
	if (auto wait = wait_for(holder.said_line("INHIBIT INACTIVE")
			&& server->focus.focused_view() == titled("plain"))) {
		return *wait;
	}
	check(server->focus.focused_view() == titled("plain"), "a click gave the plain window the keyboard");
	check(holder.said_line("INHIBIT INACTIVE"),
		"the inhibitor was told it is inactive when the keyboard moved on");
	said_before = plain.said().size();
	desktops_before = server->canvas.desktops.size();
	chord(KEY_T, mods::super);
	return after(400);
}

Result super_t_ran_for_the_plain_window() {
	check(!saw_press(plain, KEY_T, said_before),
		std::format("the plain window never saw the T of Super+T ({})", plain.since(said_before)));
	check(any_tiling(), "Super+T ran: the desktop on screen is tiled");
	return after(300);
}

// Back to the holder: its inhibitor is active again, and Super+T is its.
Result back_to_the_holder() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	View *back = titled("holder");
	check(back != nullptr, "the holder's window is still there");
	if (back != nullptr) {
		Point p = on_screen(*back, 150, 100);
		click(p.x, p.y);
	}
	return after(500);
}

Result the_inhibitor_is_active_again() {
	if (auto wait = wait_for(holder.count("INHIBIT ACTIVE") == 2)) {
		return *wait;
	}
	check(server->focus.focused_view() == titled("holder"), "a click gave the holder the keyboard");
	check(holder.count("INHIBIT ACTIVE") == 2, "its inhibitor is active again");
	said_before = holder.said().size();
	chord(KEY_T, mods::super);
	return after(400);
}

Result super_t_is_the_holders_again() {
	check(saw_press(holder, KEY_T, said_before),
		std::format("the holder received Super+T once more ({})", holder.since(said_before)));
	check(any_tiling(), "and the tiling the plain window switched on stayed on");
	return after(100);
}

} // namespace

int main() {
	if (!begin("protocols", {"WAYLAND_CANVAS_BIN", "CANVAS_SEAT_CLIENT"})) {
		return 2;
	}
	// A stub systemctl first on PATH: a run that is not a login starts no
	// session services, and the machine's own user manager is never spoken to.
	std::string stubs = scratch_dir("bin");
	write_script(stubs + "/systemctl", "#!/usr/bin/env bash\nexit 0\n");
	put_first_on_path(stubs);
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	return run(options, {
		{"devices and the plain window", devices_and_windows},
		{"the plain window mapped, then the holder", plain_mapped_then_the_holder},
		{"the holder mapped", holder_mapped},
		{"Super+T went to the holder", super_t_went_to_the_holder},
		{"the VT chord was the compositor's", the_vt_chord_was_the_compositors},
		{"the inhibitor stood down", the_inhibitor_stood_down},
		{"Super+T ran for the plain window", super_t_ran_for_the_plain_window},
		{"back to the holder", back_to_the_holder},
		{"the inhibitor is active again", the_inhibitor_is_active_again},
		{"Super+T is the holder's again", super_t_is_the_holders_again},
	});
}
