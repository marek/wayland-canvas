// End-to-end protocols scenario (docs/intents/platform/protocols.md): the
// tests' own clients (tests/clients/seat-client.c and its kin) report what
// reaches them through the protocols a desktop session leans on beyond
// xdg-shell. Keyboard-shortcuts inhibition: a window that asked keeps Super+T,
// a window that did not loses it, only the VT switch stays the compositor's,
// and Super+Escape takes the shortcuts back from a window that holds them.
// Pointer constraints: a locked pointer holds the cursor while relative motion
// arrives, a confined one stays in its region on a zoomed canvas, and both end
// when the window loses the keyboard. Text input and input method: the keys,
// the pre-edit and the commit go where the relay sends them, and the popup is
// drawn beside the text cursor, on the plane and on the screen. Security
// context: a client connected through a context's socket is offered none of
// the privileged globals, and a plain client is.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <linux/input-event-codes.h>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include "canvas/desktop.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "open_globals.h"
#include "platform/layer.h"
#include "platform/output.h"
#include "platform/sandbox.h"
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

// A window that holds every key would trap the user; Super+Escape is the
// way out, fixed like the VT chords.
Result super_escape_is_pressed() {
	check(server->hint.text() != "Shortcuts are back", "the hint is not showing before the way out is taken");
	said_before = holder.said().size();
	chord(KEY_ESC, mods::super);
	return after(400);
}

Result the_shortcuts_are_back() {
	check(holder.count("INHIBIT INACTIVE") == 2,
		std::format("the holder was told its inhibitor is inactive ({})", holder.since(said_before)));
	check(!saw_press(holder, KEY_ESC, said_before),
		"the Escape of Super+Escape never reached the holder");
	check(server->focus.focused_view() == titled("holder"), "the holder still has the keyboard");
	check(server->hint.text() == "Shortcuts are back", "a hint says the shortcuts are back");
	check(any_tiling(), "the tiling stayed as it was");
	said_before = holder.said().size();
	chord(KEY_T, mods::super);
	return after(400);
}

Result super_t_ran_for_the_compositor() {
	check(!saw_press(holder, KEY_T, said_before),
		std::format("the holder did not see the T of Super+T ({})", holder.since(said_before)));
	check(!any_tiling(), "Super+T ran: the desktop on screen is no longer tiled");
	// The window gets the keyboard again, and with it the inhibitor.
	View *other = titled("plain");
	if (other != nullptr) {
		Point p = on_screen(*other, 20, 20);
		click(p.x, p.y);
	}
	return after(500);
}

Result back_to_the_holder_once_more() {
	if (auto wait = wait_for(server->focus.focused_view() == titled("plain") && settled())) {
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

Result the_inhibitor_returned() {
	if (auto wait = wait_for(holder.count("INHIBIT ACTIVE") == 3)) {
		return *wait;
	}
	check(holder.count("INHIBIT ACTIVE") == 3,
		"the inhibitor is active again when the holder gets the keyboard back");
	said_before = holder.said().size();
	chord(KEY_T, mods::super);
	return after(400);
}

Result and_super_t_is_the_holders() {
	check(saw_press(holder, KEY_T, said_before),
		std::format("Super+T reached the holder again ({})", holder.since(said_before)));
	check(!any_tiling(), "and ran nothing");
	return after(100);
}

// Pointer constraints and relative motion. Each step drives the fake mouse
// and reads what the window under it was told, and where the cursor is.
Child locker; // asks for the pointer locked, with a position hint
Child confiner; // asks for it confined to a region
Child other; // takes the keyboard from either

Point cursor_mark;
std::size_t motions_before = 0;
wlr_box box_before{};

Point cursor_on_output() {
	return {server->cursor->x - output().lx, server->cursor->y - output().ly};
}

// The last "<prefix> <x> <y>" a client said, if it said one.
std::optional<Point> last_pair(Child &c, std::string_view prefix) {
	std::string_view said = c.said();
	std::size_t at = said.rfind(prefix);
	if (at == std::string_view::npos) {
		return std::nullopt;
	}
	double x = 0, y = 0;
	std::string tail(said.substr(at + prefix.size()));
	if (std::sscanf(tail.c_str(), " %lf %lf", &x, &y) != 2) {
		return std::nullopt;
	}
	return Point{x, y};
}

bool near(Point a, Point b, double within) {
	return std::abs(a.x - b.x) <= within && std::abs(a.y - b.y) <= within;
}

// The surface px one layout px is on a window at the camera the output shows.
double surface_scale_now() {
	return 1.0 / output().camera.drawn().zoom;
}

Result the_locker_starts() {
	plain.stop();
	holder.stop();
	check(locker.start_client("CANVAS_SEAT_CLIENT", {"--size=400x300", "--title=locker",
			"--colour=0x40a060", "--lock", "--hint=50,60"}),
		"the locking seat client started");
	return after(500);
}

Result the_locker_mapped_and_the_pointer_enters() {
	if (auto wait = wait_for(titled("locker") != nullptr && locker.said_line("MAPPED 400x300")
			&& settled(), {.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(!locker.said_line("NO POINTER CONSTRAINTS") && !locker.said_line("NO RELATIVE POINTER"),
		"the compositor offers pointer-constraints and relative-pointer");
	check(server->focus.focused_view() == titled("locker"), "the locker has the keyboard");
	Point p = on_screen(*titled("locker"), 200, 150);
	move_to(p.x, p.y);
	return after(500);
}

Result the_pointer_is_locked_and_moves_by_relative_motion() {
	if (auto wait = wait_for(locker.said_line("LOCKED"))) {
		return *wait;
	}
	check(locker.said_line("LOCKED"), "the pointer over the window with the keyboard is locked");
	check(locker.count("POINTER ENTER") == 1, "the pointer entered the window");
	cursor_mark = cursor_on_output();
	motions_before = static_cast<std::size_t>(locker.count("POINTER MOTION"));
	move_by(30, 20);
	move_by(-5, 7);
	return after(300);
}

Result the_cursor_held_still() {
	double s = surface_scale_now();
	check(near(cursor_on_output(), cursor_mark, 0.0),
		std::format("a locked pointer does not move the cursor ({:.2f}, {:.2f} -> {:.2f}, {:.2f})",
			cursor_mark.x, cursor_mark.y, cursor_on_output().x, cursor_on_output().y));
	check(locker.said_line(std::format("RELATIVE {:.1f} {:.1f}", 30 * s, 20 * s))
			&& locker.said_line(std::format("RELATIVE {:.1f} {:.1f}", -5 * s, 7 * s)),
		std::format("while the relative motion reached the window ({})",
			locker.since(locker.said().size() > 160 ? locker.said().size() - 160 : 0)));
	check(locker.count("POINTER MOTION") == static_cast<int>(motions_before),
		"and no wl_pointer motion did");
	// A compositor grab still works over a locked pointer.
	View *view = titled("locker");
	box_before = view->frame_box();
	key(KEY_LEFTMETA, true);
	button(BTN_LEFT, true);
	for (int i = 0; i < 5; i++) {
		move_by(8, 6);
	}
	button(BTN_LEFT, false);
	key(KEY_LEFTMETA, false);
	return after(400);
}

Result super_drag_moved_the_window_over_the_lock() {
	wlr_box now = titled("locker")->frame_box();
	check(now.x > box_before.x + 20 && now.y > box_before.y + 15,
		std::format("Super+drag moved the window while the pointer was locked ({},{} -> {},{})",
			box_before.x, box_before.y, now.x, now.y));
	cursor_mark = cursor_on_output();
	move_by(25, 25);
	return after(300);
}

Result and_the_lock_held_again_after_it() {
	check(near(cursor_on_output(), cursor_mark, 0.0),
		"the pointer is locked again once the grab is over");
	// The client lets go after saying where the cursor belongs.
	tap(KEY_U);
	return after(500);
}

Result the_hint_put_the_cursor() {
	check(locker.said_line("CONSTRAINT RELEASED"), "the locker let go of the lock");
	Point hint = on_screen(*titled("locker"), 50, 60);
	check(near(cursor_on_output(), hint, 1.0),
		std::format("the cursor went to the position hint ({:.1f}, {:.1f}; wanted {:.1f}, {:.1f})",
			cursor_on_output().x, cursor_on_output().y, hint.x, hint.y));
	cursor_mark = cursor_on_output();
	move_by(10, 0);
	return after(300);
}

Result and_the_pointer_moves_again() {
	check(near(cursor_on_output(), Point{cursor_mark.x + 10, cursor_mark.y}, 0.01),
		"without the lock the pointer moves by what the mouse moved");
	locker.stop();
	check(confiner.start_client("CANVAS_SEAT_CLIENT", {"--size=400x300", "--title=confiner",
			"--colour=0xa04060", "--confine=100,80,100,60"}),
		"the confining seat client started");
	return after(500);
}

Result the_confiner_mapped_at_half_zoom() {
	if (auto wait = wait_for(titled("confiner") != nullptr && confiner.said_line("MAPPED 400x300")
			&& settled(), {.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	View *view = titled("confiner");
	wlr_box box = view->frame_box();
	output().camera.jump(Camera{.cx = box.x + box.width / 2.0, .cy = box.y + box.height / 2.0,
		.zoom = 0.5});
	return after(400);
}

Result the_pointer_enters_the_region() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(std::abs(output().camera.drawn().zoom - 0.5) < 1e-9, "the output shows the canvas at 50 %");
	Point p = on_screen(*titled("confiner"), 150, 110);
	move_to(p.x, p.y);
	return after(500);
}

Result the_pointer_is_confined() {
	if (auto wait = wait_for(confiner.said_line("CONFINED"))) {
		return *wait;
	}
	check(confiner.said_line("CONFINED"), "the pointer over the window with the keyboard is confined");
	move_by(2000, 2000);
	return after(300);
}

Result it_stopped_at_the_far_corner() {
	View *view = titled("confiner");
	Point tl = on_screen(*view, 100, 80), br = on_screen(*view, 200, 140);
	Point at = cursor_on_output();
	check(at.x >= tl.x && at.x <= br.x && at.y >= tl.y && at.y <= br.y,
		std::format("a confined pointer pushed far stays in the region as drawn ({:.2f}, {:.2f} in {:.2f},{:.2f}..{:.2f},{:.2f})",
			at.x, at.y, tl.x, tl.y, br.x, br.y));
	check(near(at, br, 1.0), "and went as far as the corner");
	std::optional<Point> last = last_pair(confiner, "POINTER MOTION");
	check(last.has_value() && last->x >= 199 && last->x < 200 && last->y >= 139 && last->y < 140,
		std::format("the window was told the pointer is at the corner of its region ({:.1f}, {:.1f})",
			last ? last->x : -1, last ? last->y : -1));
	check(confiner.said_line(std::format("RELATIVE {:.1f} {:.1f}", 2000 * surface_scale_now(),
			2000 * surface_scale_now())),
		"and the full relative motion reached it, in its own px");
	move_by(-5000, -5000);
	return after(300);
}

Result and_the_near_corner() {
	View *view = titled("confiner");
	Point tl = on_screen(*view, 100, 80), br = on_screen(*view, 200, 140);
	Point at = cursor_on_output();
	check(at.x >= tl.x && at.y >= tl.y && at.x <= br.x && at.y <= br.y && near(at, tl, 1.0),
		std::format("pushed back it stops at the other corner ({:.2f}, {:.2f})", at.x, at.y));
	// Another window takes the keyboard: the confinement ends with it.
	check(other.start_client("CANVAS_SEAT_CLIENT", {"--size=200x150", "--title=other",
			"--colour=0x4060a0"}),
		"a second seat client started");
	return after(500);
}

Result the_keyboard_moved_on() {
	if (auto wait = wait_for(titled("other") != nullptr && confiner.said_line("UNCONFINED"),
			{.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(confiner.said_line("UNCONFINED"),
		"the confinement ended when another window took the keyboard");
	move_by(-3000, 0);
	return after(300);
}

Result and_the_cursor_left_the_region() {
	View *view = titled("confiner");
	Point tl = on_screen(*view, 100, 80);
	check(cursor_on_output().x < tl.x - 5,
		"the pointer left the region once the window lost the keyboard");
	confiner.stop();
	other.stop();
	return after(100);
}

// text-input-v3 and input-method-v2. The test input method (tests/clients/
// input-method-client.c) takes the keyboard while a text input is active, uses
// A as a pre-edit and B as a commit, and hands every other key back through a
// virtual keyboard; the window's text input (seat-client --text-input) says
// where its text cursor is and reports what it is sent. A popup is checked
// against the screenshot: a solid colour next to the text cursor.
Child typing; // a window with a text input, its text cursor at (40, 50, 10, 16)
Child method; // the input method
Child method_again; // the input method after the first one went
Child second; // a window without a text input
Child shell_typing; // a shell surface with a text input

std::size_t method_before = 0;
std::size_t typing_before = 0;

constexpr uint32_t window_fill = 0x2040a0;
constexpr uint32_t popup_fill = 0xa0c020;
constexpr uint32_t layer_fill = 0x802040;
constexpr int popup_w = 160, popup_h = 60;
constexpr int text_x = 40, text_y = 50, text_h = 16;

bool said_in_order(Child &c, std::string_view first, std::string_view then) {
	std::string_view said = c.said();
	std::size_t at = said.find(first);
	return at != std::string_view::npos && said.find(then, at) != std::string_view::npos;
}

bool colour_is(const Image &image, Point at, uint32_t rgb) {
	int x = int(std::lround(at.x)), y = int(std::lround(at.y));
	if (x < 0 || y < 0 || x >= image.width() || y >= image.height()) {
		return false;
	}
	return (image.pixel(x, y) & 0xffffff) == rgb;
}

// The popup drawn where `origin` puts its top-left corner, `scale` screen px
// to a popup px: its inside is the popup's colour, and a step outside each
// edge it shares with the window behind is that window's.
void check_popup_drawn(const char *name, Point origin, double scale, uint32_t behind,
		const char *what) {
	std::optional<Image> image = read_shot(name);
	check(image.has_value(), std::format("the {} screenshot was taken", what));
	if (!image.has_value()) {
		return;
	}
	auto at = [&](double dx, double dy) {
		return Point{origin.x + dx * scale, origin.y + dy * scale};
	};
	check(colour_is(*image, at(8, 8), popup_fill) && colour_is(*image, at(popup_w - 8, 8), popup_fill)
			&& colour_is(*image, at(8, popup_h - 8), popup_fill)
			&& colour_is(*image, at(popup_w - 8, popup_h - 8), popup_fill),
		std::format("the popup is drawn in its colour at the text cursor's {} corner to corner", what));
	check(colour_is(*image, at(-8, 8), behind) && colour_is(*image, at(popup_w + 8, 8), behind)
			&& colour_is(*image, at(8, popup_h + 8), behind) && colour_is(*image, at(8, -8), behind),
		std::format("and nothing of it is drawn a step outside its edges ({})", what));
}

Result the_typing_window_starts() {
	check(typing.start_client("CANVAS_SEAT_CLIENT", {"--size=500x300", "--title=typing",
			"--colour=0x2040a0", "--text-input=40,50,10,16"}),
		"the seat client with a text input started");
	return after(500);
}

Result the_window_waits_for_an_input_method() {
	if (auto wait = wait_for(titled("typing") != nullptr && typing.said_line("MAPPED 500x300")
			&& server->focus.focused_view() == titled("typing") && settled(),
			{.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(!typing.said_line("NO TEXT INPUT"), "the compositor offers text-input-v3");
	check(typing.count("TEXT ENTER") == 0,
		"a text input is not entered while no input method runs");
	// The canvas at 100 %, the window in the middle.
	wlr_box box = titled("typing")->frame_box();
	output().camera.jump(Camera{.cx = box.x + box.width / 2.0, .cy = box.y + box.height / 2.0,
		.zoom = 1.0});
	check(method.start_client("CANVAS_INPUT_METHOD_CLIENT", {"--popup=160x60", "--colour=0xa0c020"}),
		"the input method started");
	return after(500);
}

Result the_input_method_is_told() {
	if (auto wait = wait_for(method.said_line("IM GRAB") && typing.said_line("TEXT ENTER")
			&& method.count("IM POPUP") >= 1 && settled())) {
		return *wait;
	}
	check(!method.said_line("NO INPUT METHOD"), "the compositor offers input-method-v2");
	check(!method.said_line("IM UNAVAILABLE"), "and takes the input method as the seat's");
	check(typing.count("TEXT ENTER") == 1,
		"the text input was entered once an input method turned up");
	check(said_in_order(method, "IM ACTIVATE", "IM DONE"),
		"the input method was activated: the activate, then a done");
	check(method.said_line("IM SURROUNDING hello 5 5"),
		"it was sent the text around the cursor");
	check(method.said_line("IM CONTENT 0 0"), "and the content type");
	check(method.said_line("IM GRAB"), "it took the keyboard once active");
	check(method.said_line(std::format("IM POPUP 0 {} 10 {}", -text_h, text_h)),
		std::format("its popup was told where the text cursor is in the popup's px ({})",
			method.said()));
	shot("popup_plane");
	return after(300);
}

Result the_popup_is_beside_the_cursor() {
	if (auto wait = wait_for(!shot_running())) {
		return *wait;
	}
	View *view = titled("typing");
	check_popup_drawn("popup_plane", on_screen(*view, text_x, text_y + text_h), 1.0, window_fill,
		"window");
	method_before = method.said().size();
	typing_before = typing.said().size();
	tap(KEY_A);
	return after(300);
}

Result the_key_started_a_preedit() {
	check(method.said_line("IM KEY 30 pressed", method_before)
			&& method.said_line("IM KEY 30 released", method_before),
		std::format("the input method's grab received the key and its release ({})",
			method.since(method_before)));
	check(typing.said_line("TEXT PREEDIT a-pre 0 5", typing_before),
		std::format("the window's text input got the pre-edit ({})", typing.since(typing_before)));
	check(typing.said_line("TEXT DONE", typing_before), "and a done to apply it");
	check(!saw_press(typing, KEY_A, typing_before),
		"the key itself never reached the window: the input method used it");
	typing_before = typing.said().size();
	tap(KEY_B);
	return after(300);
}

Result the_key_committed_text() {
	check(typing.said_line("TEXT DELETE 2 0", typing_before),
		std::format("the text input was told to delete around the cursor ({})",
			typing.since(typing_before)));
	check(typing.said_line("TEXT COMMIT かな", typing_before),
		"and to insert the committed text");
	check(!saw_press(typing, KEY_B, typing_before), "the window never got the key");
	typing_before = typing.said().size();
	method_before = method.said().size();
	tap(KEY_C);
	return after(300);
}

Result a_key_it_did_not_use_went_on() {
	check(method.said_line("IM KEY 46 pressed", method_before),
		"the input method's grab received a key it has no use for");
	check(saw_press(typing, KEY_C, typing_before),
		std::format("and the window got it back through the virtual keyboard ({})",
			typing.since(typing_before)));
	// Bindings are matched before the grab: Super+T is the compositor's.
	typing_before = typing.said().size();
	method_before = method.said().size();
	chord(KEY_T, mods::super);
	return after(400);
}

Result bindings_came_first() {
	check(any_tiling(), "Super+T ran with the input method active");
	check(!method.said_line("IM KEY 20 pressed", method_before),
		std::format("the input method never saw the T ({})", method.since(method_before)));
	check(!saw_press(typing, KEY_T, typing_before), "nor did the window");
	chord(KEY_T, mods::super);
	return after(400);
}

Result a_window_without_a_text_input_takes_the_keyboard() {
	check(!any_tiling(), "Super+T ran again: tiling is off");
	check(second.start_client("CANVAS_SEAT_CLIENT", {"--size=200x150", "--title=second",
			"--colour=0x602040"}),
		"a seat client without a text input started");
	return after(500);
}

Result the_text_input_left() {
	if (auto wait = wait_for(titled("second") != nullptr && typing.count("TEXT LEAVE") == 1
			&& method.said_line("IM RELEASE") && settled(), {.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(server->focus.focused_view() == titled("second"), "the new window has the keyboard");
	check(typing.count("TEXT LEAVE") == 1, "the first window's text input left with the keyboard");
	check(method.count("IM DEACTIVATE") == 1 && method.said_line("IM RELEASE"),
		"the input method was deactivated and let the keyboard go");
	typing_before = typing.said().size();
	method_before = method.said().size();
	tap(KEY_C);
	return after(300);
}

Result keys_go_to_the_window_alone() {
	check(!method.said_line("IM KEY 46 pressed", method_before),
		std::format("with no text input active the input method sees no key ({})",
			method.since(method_before)));
	check(!saw_press(typing, KEY_C, typing_before), "and the window that lost the keyboard none");
	// The keyboard goes back: the text input enters again.
	View *back = titled("typing");
	Point p = on_screen(*back, 20, 20); // clear of the smaller window on top
	click(p.x, p.y);
	return after(500);
}

Result the_text_input_entered_again() {
	if (auto wait = wait_for(typing.count("TEXT ENTER") == 2 && method.count("IM GRAB") == 2)) {
		return *wait;
	}
	check(server->focus.focused_view() == titled("typing"), "a click gave the first window the keyboard");
	check(typing.count("TEXT ENTER") == 2 && method.count("IM ACTIVATE") == 2,
		"its text input entered again and the input method was activated again");
	// The input method goes away with the window focused.
	method.stop();
	return after(500);
}

Result the_input_method_went() {
	if (auto wait = wait_for(typing.count("TEXT LEAVE") == 2)) {
		return *wait;
	}
	check(typing.count("TEXT LEAVE") == 2, "the text input left when the input method went");
	typing_before = typing.said().size();
	tap(KEY_C);
	return after(300);
}

Result keys_reach_the_window_without_it() {
	check(saw_press(typing, KEY_C, typing_before),
		"with the input method gone the window gets its keys as they are");
	check(method_again.start_client("CANVAS_INPUT_METHOD_CLIENT",
			{"--popup=160x60", "--colour=0xa0c020"}),
		"an input method started again");
	return after(500);
}

Result the_new_input_method_is_active() {
	if (auto wait = wait_for(typing.count("TEXT ENTER") == 3 && method_again.said_line("IM GRAB")
			&& method_again.count("IM POPUP") >= 1 && settled())) {
		return *wait;
	}
	check(typing.count("TEXT ENTER") == 3 && method_again.said_line("IM ACTIVATE"),
		"the focused window's text input entered with the new input method");
	// Zoomed out: the popup is drawn at the window's zoom, as its xdg popups are.
	wlr_box box = titled("typing")->frame_box();
	output().camera.jump(Camera{.cx = box.x + box.width / 2.0, .cy = box.y + box.height / 2.0,
		.zoom = 0.5});
	return after(400);
}

Result the_popup_follows_the_zoom() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(std::abs(output().camera.drawn().zoom - 0.5) < 1e-9, "the output shows the canvas at 50 %");
	shot("popup_zoomed");
	return after(300);
}

Result the_popup_is_half_size() {
	if (auto wait = wait_for(!shot_running())) {
		return *wait;
	}
	View *view = titled("typing");
	check_popup_drawn("popup_zoomed", on_screen(*view, text_x, text_y + text_h), 0.5, window_fill,
		"zoomed window");
	check(shell_typing.start_client("CANVAS_SEAT_CLIENT", {"--layer=imshell", "--size=300x200",
			"--colour=0x802040", "--text-input=30,40,10,16"}),
		"a shell surface with a text input started");
	return after(500);
}

Result the_shell_surface_has_the_text_input() {
	if (auto wait = wait_for(layer_named("imshell") != nullptr && shell_typing.said_line("TEXT ENTER")
			&& method_again.count("IM ACTIVATE") == 2 && settled(),
			{.budget_ms = mapping_budget_ms})) {
		return *wait;
	}
	check(!shell_typing.said_line("NO LAYER SHELL"), "the compositor offers layer-shell");
	check(typing.count("TEXT LEAVE") == 3, "the window's text input left");
	check(shell_typing.count("TEXT ENTER") == 1,
		"the shell surface that holds the keyboard has its text input entered");
	check(method_again.count("IM ACTIVATE") == 2, "and the input method is active for it");
	shot("popup_screen");
	return after(300);
}

Result the_popup_is_on_the_screen() {
	if (auto wait = wait_for(!shot_running())) {
		return *wait;
	}
	LayerSurface *layer = layer_named("imshell");
	check(layer != nullptr, "the shell surface is mapped");
	if (layer != nullptr) {
		// A shell surface is not on the plane: its popup is drawn at full size
		// whatever the canvas shows.
		check_popup_drawn("popup_screen", Point{double(layer->geo.x + 30),
			double(layer->geo.y + 40 + 16)}, 1.0, layer_fill, "shell surface");
	}
	shell_typing.stop();
	typing.stop();
	second.stop();
	method_again.stop();
	return after(100);
}

// security-context-v1. A sandbox engine (tests/clients/security-client.c) makes
// a context for a socket of its own, and lists the globals it is offered on its
// plain connection and on a connection through that socket.
Child sandbox_engine;

// The interfaces a `label` line of the client's report names.
std::set<std::string> listed(Child &c, std::string_view label) {
	std::set<std::string> found;
	std::string prefix = std::string(label) + " ";
	std::string_view said = c.said();
	std::size_t at = 0;
	while (at < said.size()) {
		std::size_t end = said.find('\n', at);
		if (end == std::string_view::npos) {
			end = said.size();
		}
		std::string_view line = said.substr(at, end - at);
		if (line.starts_with(prefix) && line != prefix + "DONE") {
			found.emplace(line.substr(prefix.size()));
		}
		at = end + 1;
	}
	return found;
}

std::string joined(const std::set<std::string> &names) {
	std::string out;
	for (const std::string &name : names) {
		out += (out.empty() ? "" : ", ") + name;
	}
	return out;
}

Result a_sandbox_engine_makes_a_context() {
	check(sandbox_engine.start_client("CANVAS_SECURITY_CLIENT", {scratch_dir("sandbox")}),
		"the sandbox engine started");
	return after(500);
}

Result the_sandboxed_client_sees_fewer_globals() {
	if (auto wait = wait_for(sandbox_engine.said_line("CONTEXT ENDED")
			|| !sandbox_engine.running())) {
		return *wait;
	}
	check(!sandbox_engine.said_line("NO SECURITY CONTEXT"), "the compositor offers security-context-v1");
	check(sandbox_engine.said_line("CONTEXT COMMITTED") && sandbox_engine.said_line("SANDBOXED DONE"),
		std::format("a connection through the context's socket was accepted ({})",
			sandbox_engine.said()));
	std::set<std::string> plain_sees = listed(sandbox_engine, "PLAIN");
	std::set<std::string> sandboxed_sees = listed(sandbox_engine, "SANDBOXED");
	for (std::string_view name : {"zwlr_screencopy_manager_v1", "zwlr_data_control_manager_v1",
			"ext_data_control_manager_v1", "zwp_virtual_keyboard_manager_v1"}) {
		check(plain_sees.contains(std::string(name)), std::format("a plain client is offered {}", name));
		check(!sandboxed_sees.contains(std::string(name)),
			std::format("a sandboxed client is not offered {}", name));
	}
	// Every privileged global the compositor has is hidden, and nothing else is.
	std::set<std::string> expected = plain_sees;
	for (std::string_view name : sandbox::privileged_interfaces()) {
		expected.erase(std::string(name));
	}
	check(sandboxed_sees == expected,
		std::format("a sandboxed client is offered exactly the open globals (offered: {}; expected: {})",
			joined(sandboxed_sees), joined(expected)));
	for (const std::string &name : sandboxed_sees) {
		bool open = std::ranges::find(open_globals, name) != std::end(open_globals);
		check(open, std::format("{} has a policy: it is on the open list", name));
	}
	check(!plain_sees.contains(std::string(sandbox::xwayland_shell)),
		"a plain client is not offered the Xwayland shell");
	// protocols.md lists every global the compositor creates, by interface.
	const char *source = std::getenv("CANVAS_SOURCE");
	std::optional<std::string> doc = source == nullptr ? std::nullopt
		: read_file(std::format("{}/docs/intents/platform/protocols.md", source));
	check(doc.has_value(), "docs/intents/platform/protocols.md is readable");
	if (doc.has_value()) {
		std::set<std::string> created = plain_sees;
		for (std::string_view name : sandbox::privileged_interfaces()) {
			created.emplace(name);
		}
		created.emplace(sandbox::xwayland_shell);
		for (const std::string &name : created) {
			check(doc->contains(std::format("`{}`", name)),
				std::format("protocols.md names the global {}", name));
		}
	}
	check(sandbox_engine.said_line("BIND REFUSED"),
		"a sandboxed client that binds a hidden global by its name is refused");
	check(sandbox_engine.said_line("CONTEXT ENDED"),
		"the socket stopped accepting once the sandbox's close fd hung up");
	sandbox_engine.stop();
	return after(100);
}

} // namespace

int main() {
	if (!begin("protocols", {"WAYLAND_CANVAS_BIN", "CANVAS_SEAT_CLIENT", "CANVAS_INPUT_METHOD_CLIENT",
		"CANVAS_SECURITY_CLIENT"})) {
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
		{"Super+Escape is pressed", super_escape_is_pressed},
		{"the shortcuts are back", the_shortcuts_are_back},
		{"Super+T ran for the compositor", super_t_ran_for_the_compositor},
		{"back to the holder once more", back_to_the_holder_once_more},
		{"the inhibitor returned", the_inhibitor_returned},
		{"Super+T is the holder's", and_super_t_is_the_holders},
		{"the locker starts", the_locker_starts},
		{"the locker mapped and the pointer enters", the_locker_mapped_and_the_pointer_enters},
		{"the pointer is locked and moves by relative motion",
			the_pointer_is_locked_and_moves_by_relative_motion},
		{"the cursor held still", the_cursor_held_still},
		{"Super+drag moved the window over the lock", super_drag_moved_the_window_over_the_lock},
		{"and the lock held again after it", and_the_lock_held_again_after_it},
		{"the hint put the cursor", the_hint_put_the_cursor},
		{"and the pointer moves again", and_the_pointer_moves_again},
		{"the confiner mapped at half zoom", the_confiner_mapped_at_half_zoom},
		{"the pointer enters the region", the_pointer_enters_the_region},
		{"the pointer is confined", the_pointer_is_confined},
		{"it stopped at the far corner", it_stopped_at_the_far_corner},
		{"and the near corner", and_the_near_corner},
		{"the keyboard moved on", the_keyboard_moved_on},
		{"and the cursor left the region", and_the_cursor_left_the_region},
		{"the typing window starts", the_typing_window_starts},
		{"the window waits for an input method", the_window_waits_for_an_input_method},
		{"the input method is told", the_input_method_is_told},
		{"the popup is beside the cursor", the_popup_is_beside_the_cursor},
		{"the key started a pre-edit", the_key_started_a_preedit},
		{"the key committed text", the_key_committed_text},
		{"a key it did not use went on", a_key_it_did_not_use_went_on},
		{"bindings came first", bindings_came_first},
		{"a window without a text input takes the keyboard",
			a_window_without_a_text_input_takes_the_keyboard},
		{"the text input left", the_text_input_left},
		{"keys go to the window alone", keys_go_to_the_window_alone},
		{"the text input entered again", the_text_input_entered_again},
		{"the input method went", the_input_method_went},
		{"keys reach the window without it", keys_reach_the_window_without_it},
		{"the new input method is active", the_new_input_method_is_active},
		{"the popup follows the zoom", the_popup_follows_the_zoom},
		{"the popup is half size", the_popup_is_half_size},
		{"the shell surface has the text input", the_shell_surface_has_the_text_input},
		{"the popup is on the screen", the_popup_is_on_the_screen},
		{"a sandbox engine makes a context", a_sandbox_engine_makes_a_context},
		{"the sandboxed client sees fewer globals", the_sandboxed_client_sees_fewer_globals},
	});
}
