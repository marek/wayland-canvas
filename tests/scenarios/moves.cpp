// End-to-end scenario for moving a window: to the desktop next door by the
// move keys (a maximized window kept fitting and restoring where it was
// carried to, a fullscreen one covering where it lands). The compositor under
// test is the real one, the windows are foot's, the keys come from the fake
// keyboard.
#include <array>
#include <cmath>
#include <format>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include "canvas/desktop.h"
#include "core/box.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/devices.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/view.h"

using namespace harness;

namespace {

wlr_box content_before{}; // the content box of the window under test, before it was maximized
Point offset_before{}; // its restore box's corner from the centre of the desktop it left
Point corner_before{}; // a window's corner from the centre of its desktop
std::size_t desktops_before = 0;
Point share_before{}; // the share of the screen's view a window's centre stands at
Rect frame_before{};
std::array<Camera, 2> cameras_before{}; // the destinations of both screens' cameras

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
}

Desktop *desk(int number) {
	return server->canvas.desktops.by_number(number);
}

// Whether `view` fills the viewport of the first output.
bool fills_the_screen(const View &view) {
	Rect frame = view.frame_rect(), screen = output().viewport();
	return std::fabs(frame.x - screen.x) < 1 && std::fabs(frame.y - screen.y) < 1
		&& std::fabs(frame.w - screen.w) < 1 && std::fabs(frame.h - screen.h) < 1;
}

// The corner of the window's frame, from the centre of the desktop.
Point corner_from_centre(const View &view, const Desktop &desktop) {
	Rect frame = view.frame_rect();
	Point centre = desktop.centre();
	return Point{frame.x - centre.x, frame.y - centre.y};
}

// Whether the frame lies on the desktop's frame, to a pixel.
bool covers(const Desktop &desktop, const View &view) {
	Rect frame = view.frame_rect();
	wlr_box area = desktop.frame();
	return std::fabs(frame.x - area.x) < 1 && std::fabs(frame.y - area.y) < 1
		&& std::fabs(frame.w - area.width) < 1 && std::fabs(frame.h - area.height) < 1;
}

Result the_window_opens() {
	attach_pointer();
	attach_keyboard();
	open_window("mover");
	return after(600);
}

// Desktop 2, above Desktop 1, at 70 %: the maximized window moves between
// scales.
Result a_desktop_of_another_scale() {
	if (auto wait = wait_for(titled("mover") != nullptr)) {
		return *wait;
	}
	View *mover = titled("mover");
	check(mover != nullptr && server->focus.focused_view() == mover,
		"the first window mapped and has the focus");
	if (mover == nullptr) {
		return finish();
	}
	content_before = mover->content_box();
	chord(KEY_2, mods::super); // makes Desktop 2 and goes there
	Desktop *d2 = desk(2);
	check(d2 != nullptr, "Super+2 made Desktop 2");
	if (d2 != nullptr) {
		server->canvas.settle_scale(d2->id(), 0.7);
	}
	chord(KEY_1, mods::super);
	return after(900);
}

Result the_window_is_maximized() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	View *mover = titled("mover");
	Desktop *d1 = desk(1), *d2 = desk(2);
	check(d1 != nullptr && output().desktop_showing() == d1 && d2 != nullptr
			&& d2->scale() < 0.71 && d2->scale() > 0.69,
		"Desktop 1 at 100 % is shown and Desktop 2 is at 70 %");
	check(d1 != nullptr && mover != nullptr && d1->contains(mover->frame_rect().cx(),
			mover->frame_rect().cy()),
		"the window stands on Desktop 1");
	chord(KEY_UP, mods::super);
	return after(600);
}

Result maximized_and_moved_up() {
	if (auto wait = wait_for(titled("mover")->mode == WindowMode::maximized && settled())) {
		return *wait;
	}
	View *mover = titled("mover");
	Desktop *d1 = desk(1);
	check(fills_the_screen(*mover), "the window fills Desktop 1's screen");
	Point centre = d1->centre();
	offset_before = Point{mover->saved.x - centre.x, mover->saved.y - centre.y};
	chord(KEY_UP, mods::super_ctrl_shift); // the move key toward Desktop 2
	return after(800);
}

// The move keys use the canvas's verb: the restore box went with the window,
// and the window is fitted to where it landed.
Result the_restore_box_went_with_it() {
	if (auto wait = wait_for(output().desktop_showing() == desk(2) && settled())) {
		return *wait;
	}
	View *mover = titled("mover");
	Desktop *d2 = desk(2);
	check(mover->mode == WindowMode::maximized, "the window is still maximized");
	check(fills_the_screen(*mover),
		"it fills the screen at Desktop 2's scale, where the view followed");
	Point centre = d2->centre();
	check_near(mover->saved.x - centre.x, offset_before.x, 1,
		"the restore box kept its offset from the desktop's centre across (x)");
	check_near(mover->saved.y - centre.y, offset_before.y, 1,
		"the restore box kept its offset from the desktop's centre across (y)");
	chord(KEY_UP, mods::super); // restores
	return after(600);
}

Result restored_at_its_own_size_on_the_new_desktop() {
	View *mover = titled("mover");
	if (auto wait = wait_for(mover->mode == WindowMode::normal
			&& mover->content_box().width == content_before.width
			&& mover->content_box().height == content_before.height)) {
		return *wait;
	}
	Desktop *d2 = desk(2);
	wlr_box content = mover->content_box();
	check(mover->mode == WindowMode::normal && content.width == content_before.width
			&& content.height == content_before.height,
		std::format("the window came back at its own size ({}x{} of {}x{})", content.width,
			content.height, content_before.width, content_before.height));
	check(d2->contains(mover->frame_rect().cx(), mover->frame_rect().cy()),
		"it came back on the desktop it was moved to, not on the one it left");
	check(!desk(1)->contains(mover->frame_rect().cx(), mover->frame_rect().cy()),
		"and not on Desktop 1");
	shot("moves-restored-on-desktop-2");
	return after(300);
}

// A fullscreen window alone on its desktop goes fullscreen in place; moved
// onto a desktop with another window it takes a desktop of its own there.
Result a_fullscreen_window_alone() {
	chord(KEY_1, mods::super);
	return after(900);
}

Result it_opens_on_desktop_1() {
	if (auto wait = wait_for(settled() && output().desktop_showing() == desk(1))) {
		return *wait;
	}
	open_window("fs");
	return after(600);
}

Result it_goes_fullscreen_in_place() {
	if (auto wait = wait_for(titled("fs") != nullptr)) {
		return *wait;
	}
	View *fs = titled("fs");
	check(desk(1)->contains(fs->frame_rect().cx(), fs->frame_rect().cy()),
		"the second window opened on Desktop 1");
	chord(KEY_F, mods::super);
	return after(600);
}

Result it_moves_onto_the_other_window() {
	if (auto wait = wait_for(titled("fs")->mode == WindowMode::fullscreen && settled())) {
		return *wait;
	}
	check(desk(3) == nullptr, "alone on Desktop 1, it went fullscreen there in place");
	check(fills_the_screen(*titled("fs")), "and covers the screen");
	chord(KEY_UP, mods::super_ctrl_shift);
	return after(900);
}

Result it_has_a_desktop_of_its_own_there() {
	if (auto wait = wait_for(desk(3) != nullptr && output().desktop_showing() == desk(3)
			&& settled())) {
		return *wait;
	}
	View *fs = titled("fs"), *mover = titled("mover");
	Desktop *d3 = desk(3);
	check(d3 != nullptr && fs->mode == WindowMode::fullscreen && covers(*d3, *fs),
		"moved onto Desktop 2's window, the fullscreen window covers a desktop of its own");
	check(desk(2)->contains(mover->frame_rect().cx(), mover->frame_rect().cy())
			&& !d3->contains(mover->frame_rect().cx(), mover->frame_rect().cy()),
		"Desktop 2 keeps the other window");
	check(server->focus.focused_view() == fs, "the moved window has the focus");
	// On a desktop of its own it is not carried off again.
	Rect was = fs->frame_rect();
	chord(KEY_UP, mods::super_ctrl_shift);
	Rect now = fs->frame_rect();
	check(now == was && server->hint.text() == "Leave fullscreen to move the window",
		"a fullscreen window on a desktop of its own does not move, and a hint says why");
	chord(KEY_F, mods::super);
	return after(900);
}

Result leaving_fullscreen_puts_it_on_desktop_2() {
	View *fs = titled("fs");
	if (auto wait = wait_for(fs->mode == WindowMode::normal && desk(3) == nullptr
			&& settled())) {
		return *wait;
	}
	check(desk(3) == nullptr, "leaving fullscreen removed the desktop of its own");
	check(desk(2)->contains(fs->frame_rect().cx(), fs->frame_rect().cy()),
		"the window is back on Desktop 2, where it was moved to");
	check(output().desktop_showing() == desk(2), "and the screen is on Desktop 2");
	return after(300);
}

// move-to-desktop-N: the focused window goes to desktop N, made beside
// Desktop 1 first when it is missing, and the view follows.
Result a_window_for_the_numbered_keys() {
	chord(KEY_1, mods::super);
	return after(900);
}

Result it_opens_on_desktop_1_again() {
	if (auto wait = wait_for(settled() && output().desktop_showing() == desk(1))) {
		return *wait;
	}
	open_window("numbered");
	return after(600);
}

Result it_goes_to_a_desktop_that_is_missing() {
	if (auto wait = wait_for(titled("numbered") != nullptr)) {
		return *wait;
	}
	View *numbered = titled("numbered");
	check(server->focus.focused_view() == numbered, "the new window has the focus");
	check(desk(4) == nullptr, "there is no Desktop 4");
	desktops_before = server->canvas.desktops.size();
	corner_before = corner_from_centre(*numbered, *desk(1));
	chord(KEY_4, mods::super_alt);
	return after(900);
}

Result it_made_desktop_4_and_followed() {
	if (auto wait = wait_for(desk(4) != nullptr && output().desktop_showing() == desk(4)
			&& settled())) {
		return *wait;
	}
	View *numbered = titled("numbered");
	Desktop *d1 = desk(1), *d4 = desk(4);
	check(d4 != nullptr && server->canvas.desktops.size() == desktops_before + 1,
		"Super+Alt+4 made Desktop 4");
	// Beside Desktop 1 exactly as Super+4 puts it: ring 1's third slot, below.
	check(d4 != nullptr && std::fabs(d4->centre().x - d1->centre().x) < 1
			&& d4->centre().y > d1->frame().y + d1->frame().height,
		"Desktop 4 stands below Desktop 1, where Super+4 makes it");
	check(d4 != nullptr && d4->contains(numbered->frame_rect().cx(),
			numbered->frame_rect().cy()),
		"the window is on Desktop 4");
	Point corner = corner_from_centre(*numbered, *d4);
	check_near(corner.x, corner_before.x, 1,
		"it kept its offset from the desktop's centre (x)");
	check_near(corner.y, corner_before.y, 1,
		"it kept its offset from the desktop's centre (y)");
	check(server->focus.focused_view() == numbered, "and it kept the focus");
	chord(KEY_1, mods::super_alt); // an existing desktop: no new one
	return after(900);
}

Result and_back_to_desktop_1() {
	if (auto wait = wait_for(output().desktop_showing() == desk(1) && settled())) {
		return *wait;
	}
	View *numbered = titled("numbered");
	Desktop *d1 = desk(1);
	check(d1->contains(numbered->frame_rect().cx(), numbered->frame_rect().cy()),
		"Super+Alt+1 brought the window back to Desktop 1");
	check(server->canvas.desktops.size() == desktops_before + 1,
		"an existing desktop was not made again");
	Point corner = corner_from_centre(*numbered, *d1);
	check_near(corner.x, corner_before.x, 1, "with its offset from the centre unchanged (x)");
	check_near(corner.y, corner_before.y, 1, "with its offset from the centre unchanged (y)");
	return after(300);
}

// move-to-screen-*: the focused window goes to the screen that way in the
// output layout; the cameras and the focus stay.
Result a_second_screen_beside_the_first() {
	check(add_output(1024, 768) != nullptr, "a second output was plugged in");
	return after(600);
}

Result the_window_stands_at_a_known_share() {
	if (auto wait = wait_for(server->outputs.size() == 2 && settled(), {.budget_ms = 5000})) {
		return *wait;
	}
	Output &first = output();
	Output &second = *server->outputs.back();
	check(second.lx >= first.lx + first.width, "the second screen lies to the right of the first");
	// The second screen looks at a 70 % view: the landing is by share of the
	// view, not by canvas offset.
	Camera look = second.camera.current();
	look.zoom = 0.7;
	second.camera.jump(look);
	View *numbered = titled("numbered");
	Rect vp = first.viewport(), frame = numbered->frame_rect();
	numbered->translate(static_cast<int>(vp.x + 0.25 * vp.w - frame.cx()),
		static_cast<int>(vp.y + 0.40 * vp.h - frame.cy()));
	server->focus.focus_view(numbered);
	frame = numbered->frame_rect();
	share_before = Point{(frame.cx() - vp.x) / vp.w, (frame.cy() - vp.y) / vp.h};
	cameras_before = {first.camera.destination(), second.camera.destination()};
	frame_before = frame;
	chord(KEY_RIGHT, mods::super_shift);
	return after(400);
}

Result it_landed_on_the_second_screen() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Output &first = output();
	Output &second = *server->outputs.back();
	View *numbered = titled("numbered");
	Rect seen = second.camera.destination().viewport(second.width, second.height);
	Rect frame = numbered->frame_rect();
	check(seen.contains(frame.cx(), frame.cy()) && !first.viewport().contains(frame.cx(), frame.cy()),
		"Super+Shift+Right put the window in the second screen's view");
	check_near((frame.cx() - seen.x) / seen.w, share_before.x, 0.005,
		"it landed at the same share of the way across");
	check_near((frame.cy() - seen.y) / seen.h, share_before.y, 0.005,
		"and of the way down");
	check_near(frame.w, frame_before.w, 0.5, "at its own size");
	check(first.camera.destination() == cameras_before[0]
			&& second.camera.destination() == cameras_before[1],
		"neither camera moved");
	check(server->focus.focused_view() == numbered, "and the window kept the focus");
	frame_before = frame;
	chord(KEY_RIGHT, mods::super_shift); // no screen further right
	chord(KEY_UP, mods::super_shift);
	chord(KEY_DOWN, mods::super_shift);
	return after(400);
}

Result nothing_that_way_moved_nothing() {
	View *numbered = titled("numbered");
	check(numbered->frame_rect() == frame_before,
		"with no screen that way (right, up, down) the window did not move");
	check(server->focus.focused_view() == numbered, "and kept the focus");
	content_before = numbered->content_box();
	chord(KEY_UP, mods::super); // a window on a free view maximizes
	return after(600);
}

Result maximized_on_the_second_screen() {
	View *numbered = titled("numbered");
	Output &second = *server->outputs.back();
	if (auto wait = wait_for(numbered->mode == WindowMode::maximized && settled())) {
		return *wait;
	}
	Rect seen = second.camera.destination().viewport(second.width, second.height);
	Rect frame = numbered->frame_rect();
	check(std::fabs(frame.x - seen.x) < 1 && std::fabs(frame.w - seen.w) < 1
			&& std::fabs(frame.y - seen.y) < 1 && std::fabs(frame.h - seen.h) < 1,
		"the window fills the second screen's view");
	chord(KEY_LEFT, mods::super_shift);
	return after(500);
}

// The maximized window goes through the same verb: refitted to the screen it
// lands on, its restore box carried along.
Result maximized_carried_back() {
	View *numbered = titled("numbered");
	if (auto wait = wait_for(settled() && fills_the_screen(*numbered))) {
		return *wait;
	}
	Output &first = output();
	check(numbered->mode == WindowMode::maximized && fills_the_screen(*numbered),
		"Super+Shift+Left refitted the maximized window to the first screen");
	Rect rest = rect_of_box(numbered->saved);
	check(first.viewport().contains(rest.cx(), rest.cy()),
		"and its restore box went with it");
	chord(KEY_UP, mods::super);
	return after(600);
}

Result restored_on_the_first_screen() {
	View *numbered = titled("numbered");
	if (auto wait = wait_for(numbered->mode == WindowMode::normal
			&& numbered->content_box().width == content_before.width
			&& numbered->content_box().height == content_before.height)) {
		return *wait;
	}
	Rect frame = numbered->frame_rect();
	check(output().viewport().contains(frame.cx(), frame.cy()),
		"restored, the window stands on the screen it was carried to");
	// A tiled window leaves its board with the move.
	chord(KEY_T, mods::super);
	return after(600);
}

Result a_tiled_window() {
	View *numbered = titled("numbered");
	check(numbered->tiled && numbered->seated_on(desk(1)->id()),
		"Super+T tiled Desktop 1: the window holds its board's whole slice");
	chord(KEY_RIGHT, mods::super_shift);
	return after(500);
}

Result a_tiled_window_left_its_board() {
	View *numbered = titled("numbered");
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Output &second = *server->outputs.back();
	Rect seen = second.camera.destination().viewport(second.width, second.height);
	Rect frame = numbered->frame_rect();
	check(seen.contains(frame.cx(), frame.cy()), "the tiled window landed on the second screen");
	check(!numbered->tiled && !numbered->board_seat.has_value(),
		"and left the board it stood on: not tiled, no slice");
	chord(KEY_T, mods::super); // Desktop 1 untiled again
	chord(KEY_LEFT, mods::super_shift);
	return after(500);
}

// onto a screen that shows a tiled desktop: the window joins its board
Result the_second_screen_shows_a_tiled_desktop() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Output &second = *server->outputs.back();
	Desktop *d2 = desk(2);
	second.goto_desktop(*d2);
	server->canvas.toggle_tiling(d2->id());
	return after(900);
}

Result it_joins_the_board_there() {
	if (auto wait = wait_for(settled() && output().desktop_showing() == desk(1))) {
		return *wait;
	}
	Output &second = *server->outputs.back();
	check(second.desktop_showing() == desk(2) && desk(2)->tiling(),
		"the second screen shows Desktop 2, tiled");
	// Going to a desktop gave its last window the keyboard.
	server->focus.focus_view(titled("numbered"));
	chord(KEY_RIGHT, mods::super_shift);
	return after(600);
}

Result the_window_joined_desktop_2s_board() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	View *numbered = titled("numbered");
	Rect frame = numbered->frame_rect();
	wlr_box area = desk(2)->frame();
	check(numbered->seated_on(desk(2)->id()) && numbered->tiled,
		std::format("the window joined the board of the tiled desktop it landed on "
			"(frame {:.0f},{:.0f} {:.0f}x{:.0f}, desktop {},{} {}x{}, tiled {}, mode {})",
			frame.x, frame.y, frame.w, frame.h, area.x, area.y, area.width, area.height,
			numbered->tiled, static_cast<int>(numbered->mode)));
	return finish();
}

} // namespace

int main() {
	if (!begin("moves", {})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"the window opens", the_window_opens},
		{"a desktop of another scale", a_desktop_of_another_scale},
		{"the window is maximized", the_window_is_maximized},
		{"maximized and moved up", maximized_and_moved_up},
		{"the restore box went with it", the_restore_box_went_with_it},
		{"restored at its own size on the new desktop", restored_at_its_own_size_on_the_new_desktop},
		{"a fullscreen window alone", a_fullscreen_window_alone},
		{"it opens on Desktop 1", it_opens_on_desktop_1},
		{"it goes fullscreen in place", it_goes_fullscreen_in_place},
		{"it moves onto the other window", it_moves_onto_the_other_window},
		{"it has a desktop of its own there", it_has_a_desktop_of_its_own_there},
		{"leaving fullscreen puts it on Desktop 2", leaving_fullscreen_puts_it_on_desktop_2},
		{"a window for the numbered keys", a_window_for_the_numbered_keys},
		{"it opens on Desktop 1 again", it_opens_on_desktop_1_again},
		{"it goes to a desktop that is missing", it_goes_to_a_desktop_that_is_missing},
		{"it made Desktop 4 and followed", it_made_desktop_4_and_followed},
		{"and back to Desktop 1", and_back_to_desktop_1},
		{"a second screen beside the first", a_second_screen_beside_the_first},
		{"the window stands at a known share", the_window_stands_at_a_known_share},
		{"it landed on the second screen", it_landed_on_the_second_screen},
		{"nothing that way moved nothing", nothing_that_way_moved_nothing},
		{"maximized on the second screen", maximized_on_the_second_screen},
		{"maximized, carried back", maximized_carried_back},
		{"restored on the first screen", restored_on_the_first_screen},
		{"a tiled window", a_tiled_window},
		{"a tiled window left its board", a_tiled_window_left_its_board},
		{"the second screen shows a tiled desktop", the_second_screen_shows_a_tiled_desktop},
		{"it joins the board there", it_joins_the_board_there},
		{"the window joined Desktop 2's board", the_window_joined_desktop_2s_board},
	});
}
