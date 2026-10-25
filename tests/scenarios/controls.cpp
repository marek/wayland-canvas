// End-to-end scenario for the controls docs/guide/controls.md lists that no
// other scenario drives: Super + the left button moving a window from its body
// and Super + the right button resizing it, Super+Q and Alt+F4 closing, Super+W
// toggling the overview, the overview's keys (arrows, Delete, BackSpace, M, N,
// + and -), the tab's abandon button, and the overview's 4-finger swipe up, plain
// 2-finger pinch and 2-finger scroll. The compositor under test is the real one;
// every input is a fake device's.
#include <cmath>
#include <format>
#include <linux/input-event-codes.h>
#include <optional>
#include "canvas/desktop.h"
#include "canvas/overview_chrome.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/view.h"

using namespace harness;

namespace {

Child windows;
int mapped_before = 0;
Rect frame_before;
double zoom_before = 0;
Camera camera_before;
DesktopId first_desktop{};

int mapped_windows() {
	int count = 0;
	for (View *view : server->views) {
		count += view->mapped ? 1 : 0;
	}
	return count;
}

Desktop *target_desktop(Output &o) {
	return server->canvas.desktops.find(o.overview.target().desktop);
}

// The arrow key that hops from `from` toward `to`: the axis they differ most on.
uint32_t arrow_toward(const Desktop &from, const Desktop &to) {
	double dx = to.frame().x - from.frame().x, dy = to.frame().y - from.frame().y;
	if (std::fabs(dx) >= std::fabs(dy)) {
		return dx > 0 ? KEY_RIGHT : KEY_LEFT;
	}
	return dy > 0 ? KEY_DOWN : KEY_UP;
}

Result windows_open() {
	attach_pointer();
	attach_keyboard();
	check(windows.start_client("CANVAS_WINDOWS_CLIENT",
			{"--count=3", "--prefix=ctl", "--size=300x200"}),
		"the windows client started");
	return after(500);
}

Result windows_mapped() {
	if (auto wait = wait_for(windows.said_line("MAPPED 3") && settled())) {
		return *wait;
	}
	check(mapped_windows() == 3, std::format("three windows mapped ({})", mapped_windows()));
	first_desktop = server->canvas.desktops.all().front().id();
	View *one = titled("ctl-3");
	check(one != nullptr, "ctl-3 is there");
	if (one != nullptr) {
		// A click on its body focuses it and raises it.
		Point at = on_screen(*one, 150, 100);
		click(at.x, at.y);
		frame_before = one->frame_rect();
	}
	return after(300);
}

// Super + the left button, held on a window's body (not its title bar), moves it.
Result super_left_drag_moves() {
	View *one = titled("ctl-3");
	if (one == nullptr) {
		check(false, "ctl-3 is there");
		return after(0);
	}
	Point at = on_screen(*one, 150, 100);
	key(KEY_LEFTMETA, true);
	drag(at.x, at.y, at.x + 120, at.y + 70);
	key(KEY_LEFTMETA, false);
	Rect now = one->frame_rect();
	check_near(now.x - frame_before.x, 120, 1, "Super+left-drag moved the window right");
	check_near(now.y - frame_before.y, 70, 1, "and down, by what the pointer travelled");
	check_near(now.w, frame_before.w, 1, "without resizing it");
	frame_before = now;
	return after(300);
}

// Super + the right button resizes it from the corner its body point is nearest.
Result super_right_drag_resizes() {
	View *one = titled("ctl-3");
	if (one == nullptr) {
		return after(0);
	}
	Point at = on_screen(*one, 250, 160); // the bottom-right of the body
	key(KEY_LEFTMETA, true);
	move_to(at.x, at.y);
	button(BTN_RIGHT, true);
	for (int i = 1; i <= 10; i++) {
		move_to(at.x + 8.0 * i, at.y + 5.0 * i);
	}
	button(BTN_RIGHT, false);
	key(KEY_LEFTMETA, false);
	return after(500);
}

Result resized_by_the_pointer() {
	View *one = titled("ctl-3");
	if (one == nullptr) {
		return after(0);
	}
	if (auto wait = wait_for(one->frame_rect().w > frame_before.w + 60)) {
		return *wait;
	}
	Rect now = one->frame_rect();
	check_near(now.w - frame_before.w, 80, 4, "Super+right-drag made the window wider");
	check_near(now.h - frame_before.h, 50, 4, "and taller, by what the pointer travelled");
	check_near(now.x, frame_before.x, 1, "with its top-left corner where it was");
	return after(200);
}

// Super+Q closes the focused window; Alt+F4 the next.
Result super_q_closes() {
	mapped_before = mapped_windows();
	check(server->focus.focused_view() == titled("ctl-3"), "the window just resized has the focus");
	chord(KEY_Q, mods::super);
	return after(300);
}

Result super_q_closed_it() {
	if (auto wait = wait_for(titled("ctl-3") == nullptr)) {
		return *wait;
	}
	check(mapped_windows() == mapped_before - 1, std::format("Super+Q closed the focused window and no other ({} of {} mapped)", mapped_windows(), mapped_before));
	View *next = server->focus.focused_view();
	check(next != nullptr, "the focus went to another window");
	mapped_before = mapped_windows();
	chord(KEY_F4, mods::alt);
	return after(300);
}

Result alt_f4_closed_it() {
	if (auto wait = wait_for(mapped_windows() == mapped_before - 1)) {
		return *wait;
	}
	check(mapped_windows() == mapped_before - 1, "Alt+F4 closed the focused window and no other");
	return after(300);
}

// Super+W opens the overview and a second one leaves it.
Result super_w_toggles_the_overview() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(!o.overview.active(), "the overview is closed");
	chord(KEY_W, mods::super);
	check(o.overview.active(), "Super+W opened the overview");
	return after(500);
}

Result super_w_leaves_it() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	chord(KEY_W, mods::super);
	check(!o.overview.active(), "Super+W again left it");
	return after(500);
}

Result overview_for_the_keys() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	chord(KEY_W, mods::super);
	return after(500);
}

// N makes a desktop; the arrows hop the target between the two.
Result n_makes_a_desktop() {
	Output &o = output();
	if (auto wait = wait_for(o.overview.active() && settled())) {
		return *wait;
	}
	check(server->canvas.desktops.size() == 1, "one desktop before N");
	tap(KEY_N);
	check(server->canvas.desktops.size() == 2, "N in the overview made a desktop");
	return after(500);
}

Result arrows_hop_the_target() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Desktop *d1 = server->canvas.desktops.find(first_desktop);
	Desktop *other = nullptr;
	for (const Desktop &each : server->canvas.desktops.all()) {
		if (each.id() != first_desktop) {
			other = server->canvas.desktops.find(each.id());
		}
	}
	if (d1 == nullptr || other == nullptr) {
		check(false, "two desktops stand");
		return finish();
	}
	// Whichever the target is, the arrow toward the other desktop hops there,
	// and the opposite arrow hops back.
	Desktop *here = target_desktop(o);
	Desktop *there = here == d1 ? other : d1;
	check(here == d1 || here == other, "the target is one of the two desktops");
	tap(arrow_toward(*here, *there));
	check(target_desktop(o) == there, "an arrow hopped the target to the desktop that way");
	tap(arrow_toward(*there, *here));
	check(target_desktop(o) == here, "and the opposite arrow hopped back");
	return after(500);
}

// Delete abandons the target desktop, BackSpace too.
Result delete_abandons() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Desktop *d1 = server->canvas.desktops.find(first_desktop);
	Desktop *other = nullptr;
	for (const Desktop &each : server->canvas.desktops.all()) {
		if (each.id() != first_desktop) {
			other = server->canvas.desktops.find(each.id());
		}
	}
	if (other == nullptr || d1 == nullptr) {
		check(false, "two desktops stand");
		return finish();
	}
	DesktopId target = other->id();
	o.overview.set_target(other->frame(), target, false);
	tap(KEY_DELETE);
	check(server->canvas.desktops.size() == 1 && server->canvas.desktops.find(target) == nullptr,
		"Delete abandoned the target desktop");
	tap(KEY_N);
	check(server->canvas.desktops.size() == 2, "N made another");
	Desktop *made = nullptr;
	for (const Desktop &each : server->canvas.desktops.all()) {
		if (each.id() != first_desktop) {
			made = server->canvas.desktops.find(each.id());
		}
	}
	if (made != nullptr) {
		o.overview.set_target(made->frame(), made->id(), false);
	}
	tap(KEY_BACKSPACE);
	check(server->canvas.desktops.size() == 1, "BackSpace abandoned the target desktop too");
	return after(500);
}

// M combines the nearest other desktop into the target.
Result m_combines() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	tap(KEY_N);
	check(server->canvas.desktops.size() == 2, "N made a second desktop for the combine");
	Desktop *d1 = server->canvas.desktops.find(first_desktop);
	if (d1 != nullptr) {
		o.overview.set_target(d1->frame(), d1->id(), false);
	}
	tap(KEY_M);
	check(server->canvas.desktops.size() == 1
			&& server->canvas.desktops.find(first_desktop) != nullptr,
		"M combined the other desktop into the target");
	return after(500);
}

// + and - zoom the overview.
Result plus_and_minus_zoom() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	zoom_before = o.overview.zoom();
	tap(KEY_EQUAL);
	double in = o.overview.zoom();
	check(in > zoom_before, std::format("+ zoomed the overview in ({:.3f} -> {:.3f})", zoom_before, in));
	tap(KEY_MINUS);
	tap(KEY_MINUS);
	double out = o.overview.zoom();
	check(out < in, std::format("- zoomed it out ({:.3f} -> {:.3f})", in, out));
	return after(600);
}

// The tab's abandon button abandons that desktop.
Result tab_abandon_button() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	tap(KEY_N);
	check(server->canvas.desktops.size() == 2, "N made a desktop to abandon by its tab");
	return after(600);
}

Result tab_abandon_clicked() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Desktop *made = nullptr;
	for (const Desktop &each : server->canvas.desktops.all()) {
		if (each.id() != first_desktop) {
			made = server->canvas.desktops.find(each.id());
		}
	}
	std::optional<TabLayout> layout;
	if (made != nullptr) {
		layout = overview_tab_layout(o, *made);
	}
	check(layout.has_value(), "the new desktop's tab is on screen");
	if (layout.has_value()) {
		click(layout->abandon_button.x + layout->abandon_button.width / 2.0,
			layout->abandon_button.y + layout->abandon_button.height / 2.0);
	}
	check(server->canvas.desktops.size() == 1, "the tab's abandon button abandoned that desktop");
	return after(600);
}

// The overview's finger count swiping up opens it further out.
Result four_fingers_up_zooms_out() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	// From a zoom well above the floor, so there is room to go further out.
	for (int i = 0; i < 4; i++) {
		tap(KEY_EQUAL);
	}
	zoom_before = o.camera.current().zoom;
	swipe(4, 0, -400, 10);
	return after(900);
}

Result four_fingers_went_further_out() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(o.overview.active() && o.camera.current().zoom < zoom_before - 1e-6,
		std::format("a 4-finger swipe up in the overview zoomed further out ({:.3f} -> {:.3f})",
			zoom_before, o.camera.current().zoom));
	zoom_before = o.camera.current().zoom;
	return after(200);
}

// A plain 2-finger pinch zooms the overview around the pointer.
Result plain_pinch_zooms() {
	Output &o = output();
	move_to(screen_w / 2.0, screen_h / 2.0);
	pinch(2, 1.6);
	check(o.overview.active(), "the pinch left the overview open");
	check(o.camera.current().zoom > zoom_before || o.overview.zoom() > zoom_before,
		std::format("a plain 2-finger pinch zoomed the overview in ({:.3f} -> {:.3f})",
			zoom_before, o.camera.current().zoom));
	return after(900);
}

// A 2-finger scroll pans it.
Result scroll_pans() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	camera_before = o.camera.current();
	for (int i = 0; i < 6; i++) {
		touchpad_scroll(40);
	}
	return after(700);
}

Result scrolled_and_done() {
	Output &o = output();
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Camera now = o.camera.current();
	check(o.overview.active() && (now.cx != camera_before.cx || now.cy != camera_before.cy),
		std::format("a 2-finger scroll panned the overview ({:.0f},{:.0f} -> {:.0f},{:.0f})",
			camera_before.cx, camera_before.cy, now.cx, now.cy));
	chord(KEY_W, mods::super);
	check(!o.overview.active(), "and Super+W left it");
	return finish();
}

} // namespace

int main() {
	if (!begin("controls", {"CANVAS_WINDOWS_CLIENT"})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"windows open", windows_open, true},
		{"windows mapped", windows_mapped, true},
		{"super left drag moves", super_left_drag_moves},
		{"super right drag resizes", super_right_drag_resizes},
		{"resized by the pointer", resized_by_the_pointer},
		{"super q closes", super_q_closes},
		{"super q closed it", super_q_closed_it},
		{"alt f4 closed it", alt_f4_closed_it},
		{"super w toggles the overview", super_w_toggles_the_overview},
		{"super w leaves it", super_w_leaves_it},
		{"overview for the keys", overview_for_the_keys},
		{"n makes a desktop", n_makes_a_desktop},
		{"arrows hop the target", arrows_hop_the_target},
		{"delete abandons", delete_abandons},
		{"m combines", m_combines},
		{"plus and minus zoom", plus_and_minus_zoom},
		{"tab abandon button", tab_abandon_button},
		{"tab abandon clicked", tab_abandon_clicked},
		{"four fingers up zooms out", four_fingers_up_zooms_out},
		{"four fingers went further out", four_fingers_went_further_out},
		{"plain pinch zooms", plain_pinch_zooms},
		{"scroll pans", scroll_pans},
		{"scrolled and done", scrolled_and_done},
	});
}
