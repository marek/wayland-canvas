// End-to-end scenario for window switching and focus, with real foot windows
// on two outputs and two desktops: the stacking order's one owner (a map, a
// fullscreen raise and a raise through Focus), the focus after a close or a
// minimize, going to a desktop, an unplugged screen, the Alt+Tab window
// switcher and the focus keys on a tiled board.
#include <format>
#include <linux/input-event-codes.h>
#include "core/box.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/switcher_layout.h"
#include "windows/view.h"

using namespace harness;

namespace {

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
}

// The index of `view` in the stacking order, front first; -1 when it is not in it.
int stacked(const View *view) {
	for (std::size_t i = 0; i < server->views.size(); i++) {
		if (server->views[i] == view) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

Output &second_output() {
	return *server->outputs.back();
}

// The pointer on the second output, where windows open and the cursor stands.
void point_at_second() {
	move_to(screen_w + 400, 300);
}

void point_at_first() {
	move_to(200, 200);
}

const char *title_of(const View *view) {
	return view != nullptr && view->shell_title() != nullptr ? view->shell_title() : "none";
}

Result devices_and_first_window() {
	attach_pointer();
	attach_keyboard();
	open_window("one");
	return after(300);
}

Result second_window() {
	if (auto wait = wait_for(titled("one") != nullptr)) {
		return *wait;
	}
	open_window("two");
	return after(300);
}

Result third_window() {
	if (auto wait = wait_for(titled("two") != nullptr)) {
		return *wait;
	}
	open_window("three");
	return after(300);
}

// A window enters the stacking order on top, as it maps and takes the focus.
Result a_map_stacks_on_top() {
	if (auto wait = wait_for(titled("three") != nullptr)) {
		return *wait;
	}
	View *one = titled("one"), *two = titled("two"), *three = titled("three");
	check(stacked(three) == 0 && stacked(two) == 1 && stacked(one) == 2,
		std::format("each window stacked on top as it mapped (three {}, two {}, one {})",
			stacked(three), stacked(two), stacked(one)));
	check(server->focus.focused_view() == three, "the newest window holds the focus");
	return after(100);
}

// A fullscreen raise goes through Focus: the window is first in the order
// without holding the focus.
Result a_fullscreen_raise_stacks_on_top() {
	View *one = titled("one"), *three = titled("three");
	server->focus.focus_view(three);
	one->set_fullscreen(true);
	check(stacked(one) == 0, std::format(
		"a window going fullscreen is raised above the others (at {})", stacked(one)));
	return after(300);
}

Result raise_without_the_focus() {
	View *one = titled("one"), *two = titled("two");
	one->set_fullscreen(false);
	server->focus.focus_view(titled("three"));
	server->focus.raise(*two);
	check(stacked(two) == 0, "Focus::raise lifts a window to the top");
	check(server->focus.focused_view() == titled("three"),
		"a raise does not move the focus");
	return after(300);
}

// A second screen beside the first; windows open where the pointer is.
Result second_screen() {
	check(add_output(800, 600) != nullptr, "a second output was added");
	return after(300);
}

Result windows_on_the_second_screen() {
	if (auto wait = wait_for(server->outputs.size() == 2 && settled())) {
		return *wait;
	}
	point_at_second();
	check(server->outputs.under_cursor() == &second_output(), "the pointer is on the second screen");
	open_window("four");
	return after(300);
}

Result fifth_window() {
	if (auto wait = wait_for(titled("four") != nullptr)) {
		return *wait;
	}
	open_window("five");
	return after(300);
}

// The window closed on the first screen hands the focus to a window of that
// screen, though the pointer stands on the second.
Result a_close_stays_on_its_screen() {
	if (auto wait = wait_for(titled("five") != nullptr)) {
		return *wait;
	}
	View *two = titled("two");
	check(server->outputs.viewed_by(*titled("five")) == second_output().bit
			&& server->outputs.viewed_by(*two) == output().bit,
		"the windows stand on their screens");
	server->focus.focus_view(two);
	point_at_second();
	two->close();
	return after(300);
}

Result the_focus_stayed_on_the_first_screen() {
	if (auto wait = wait_for(titled("two") == nullptr)) {
		return *wait;
	}
	View *focused = server->focus.focused_view();
	check(focused == titled("three"), std::format(
		"the last used window of the first screen took the focus ({})", title_of(focused)));
	return after(100);
}

// A minimize on the second screen, the pointer on the first: the same.
Result a_minimize_stays_on_its_screen() {
	View *five = titled("five");
	server->focus.focus_view(five);
	point_at_first();
	five->set_minimized(true);
	View *focused = server->focus.focused_view();
	check(focused == titled("four"), std::format(
		"the last used window of the second screen took the focus ({})", title_of(focused)));
	// Restored with the pointer on its own screen, which already shows it: no
	// camera moves.
	point_at_second();
	five->activate();
	check(server->focus.focused_view() == five, "restoring it focuses it again");
	return after(300);
}

// Going to a desktop: the window last used there, not the topmost.
Result going_to_a_screen_takes_the_last_used() {
	View *one = titled("one"), *three = titled("three"), *five = titled("five");
	server->focus.focus_view(three);
	server->focus.raise(*one);
	check(stacked(one) < stacked(three), "one stands above three");
	server->focus.focus_view(five);
	server->focus.focus_in(box_rounded(output().viewport()));
	check(server->focus.focused_view() == three, std::format(
		"the window used last on the screen took the focus, not the topmost ({})",
		title_of(server->focus.focused_view())));
	return after(100);
}

// The second screen is unplugged while its window holds the focus.
Result an_unplugged_screen_gives_up_the_focus() {
	View *five = titled("five");
	server->focus.focus_view(five);
	point_at_first();
	wlr_output_destroy(second_output().wlr);
	check(server->outputs.size() == 1, "the second screen is gone");
	View *focused = server->focus.focused_view();
	check(focused == titled("three"), std::format(
		"the window used last on the screen left took the focus ({})", title_of(focused)));
	return after(300);
}

// From here one screen shows two desktops side by side on the canvas; the
// windows of the screen that went stay mapped in the free area.
DesktopId desk_a{}, desk_b{};

Result first_desktop() {
	Output *o = &output();
	o->pin_desktop();
	check(o->desktop_showing() != nullptr, "the screen's view is pinned as a desktop");
	desk_a = o->desktop_showing()->id();
	o->pan(o->width, 0);
	return after(500);
}

Result second_desktop() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	Output *o = &output();
	o->pin_desktop();
	Desktop *showing = o->desktop_showing();
	check(showing != nullptr && showing->id() != desk_a, "a second desktop was pinned");
	desk_b = showing->id();
	View *three = titled("three");
	three->move(showing->frame().x + 200, showing->frame().y + 150);
	check(server->canvas.desktop_of(*three) == showing, "three stands on the second desktop");
	check(server->canvas.desktop_of(*titled("one")) != showing, "one stands elsewhere");
	return after(400);
}

// Windows in order of use before a switch: the focused one first.
std::vector<View *> order;

bool in_sight(const View *view) {
	return view->frame_rect().intersects(output().viewport());
}

// Alt+Tab released at once: to the previous window, the panel never shown.
Result a_quick_alt_tab() {
	order = server->focus.cycle_order();
	check(order.size() == 4, std::format("four windows can be switched to ({})", order.size()));
	check(order.front() == server->focus.focused_view(), "the focused window is first");
	key(KEY_LEFTALT, true);
	tap(KEY_TAB);
	check(server->switcher.active() && !server->switcher.shown(),
		"Alt+Tab holds the switcher open without showing the panel yet");
	check(server->switcher.selected_view() == order[1], "the previous window is selected");
	key(KEY_LEFTALT, false);
	check(!server->switcher.active(), "releasing Alt closed it");
	check(!server->switcher.shown(), "the panel never showed");
	check(server->focus.focused_view() == order[1], std::format(
		"a quick Alt+Tab went to the previous window ({})", title_of(server->focus.focused_view())));
	return after(600);
}

Result it_came_into_sight() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(in_sight(order[1]), "the camera went to the window");
	std::vector<View *> now = server->focus.cycle_order();
	check(now[0] == order[1] && now[1] == order[0], "the two swapped in the order of use");
	return after(100);
}

Result alt_tab_tab() {
	order = server->focus.cycle_order();
	key(KEY_LEFTALT, true);
	tap(KEY_TAB);
	tap(KEY_TAB);
	check(server->switcher.shown(), "a second Tab shows the panel");
	check(server->switcher.selected_view() == order[2], "the window before the previous one is selected");
	key(KEY_LEFTALT, false);
	check(!server->switcher.active(), "releasing Alt closed it");
	check(server->focus.focused_view() == order[2], std::format(
		"Alt+Tab Tab went to the one before ({})", title_of(server->focus.focused_view())));
	return after(600);
}

Result alt_shift_tab_goes_backwards() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	order = server->focus.cycle_order();
	key(KEY_LEFTALT, true);
	key(KEY_LEFTSHIFT, true);
	tap(KEY_TAB);
	check(server->switcher.selected_view() == order.back(), "the least recent window is selected");
	key(KEY_LEFTSHIFT, false);
	check(server->switcher.active(), "letting go of Shift alone leaves it open");
	key(KEY_LEFTALT, false);
	check(server->focus.focused_view() == order.back(), std::format(
		"Alt+Shift+Tab went to the least recent ({})", title_of(server->focus.focused_view())));
	return after(600);
}

Result the_panel_opens() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	order = server->focus.cycle_order();
	key(KEY_LEFTALT, true);
	tap(KEY_TAB);
	return after(400);
}

Result the_panel_is_on_screen() {
	check(server->switcher.active() && server->switcher.shown(),
		"the panel shows once Alt has been held past the delay");
	shot("switcher");
	return after(100);
}

// The panel's selected tile carries the accent outline; the others do not.
Result the_screenshot_shows_it() {
	std::optional<Image> image = read_shot("switcher");
	check(image.has_value(), "the screenshot was taken");
	if (image.has_value()) {
		Output &o = output();
		SwitcherLayout layout = switcher_layout(order.size(), o.width, o.height, 0);
		uint32_t accent = argb_of(server->theme.colors().accent);
		auto edge = [&](const SwitcherTile &tile) {
			return image->pixel(tile.box.x + 1, tile.box.y + tile.box.height / 2);
		};
		check(layout.tiles.size() == order.size(), "a tile for each window");
		check(edge(layout.tiles[1]) == accent, "the previous window's tile carries the accent outline");
		check(edge(layout.tiles[0]) != accent && edge(layout.tiles[2]) != accent,
			"no other tile does");
		check(image->pixel(layout.panel.x + layout.panel.width / 2, layout.panel.y + 2)
				!= image->pixel(5, 5), "the panel stands out from the backdrop");
	}
	return after(100);
}

Result escape_stays() {
	tap(KEY_ESC);
	check(!server->switcher.active(), "Escape closed the panel");
	key(KEY_LEFTALT, false);
	check(server->focus.focused_view() == order[0], std::format(
		"Escape stayed on the window ({})", title_of(server->focus.focused_view())));
	return after(100);
}

Result a_minimized_window_comes_back() {
	order = server->focus.cycle_order();
	View *hidden = order.back();
	hidden->set_minimized(true);
	check(server->focus.cycle_order().back() == hidden, "a minimized window comes last");
	check(server->focus.focused_view() == order[0], "minimizing another window moved no focus");
	key(KEY_LEFTALT, true);
	key(KEY_LEFTSHIFT, true);
	tap(KEY_TAB);
	check(server->switcher.selected_view() == hidden, "Alt+Shift+Tab selects the minimized window");
	key(KEY_LEFTSHIFT, false);
	key(KEY_LEFTALT, false);
	check(!hidden->minimized && server->focus.focused_view() == hidden,
		"the minimized window came back and holds the focus");
	return after(600);
}

// A chord rebound to one without a modifier keeps the panel open (F9, set in
// canvas.conf below) until Return.
Result a_bare_chord_stays_open() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	order = server->focus.cycle_order();
	tap(KEY_F9);
	check(server->switcher.active() && server->switcher.shown(),
		"a chord without a modifier shows the panel and keeps it");
	check(server->switcher.selected_view() == order[1], "the previous window is selected");
	tap(KEY_TAB);
	check(server->switcher.selected_view() == order[2], "Tab moves on");
	tap(KEY_LEFT);
	check(server->switcher.selected_view() == order[1], "an arrow key moves back");
	tap(KEY_TAB);
	tap(KEY_ENTER);
	check(!server->switcher.active() && server->focus.focused_view() == order[2],
		"Return went to the selected window");
	return after(600);
}

Result a_click_goes() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	order = server->focus.cycle_order();
	tap(KEY_F9);
	check(server->switcher.shown(), "the panel is open again");
	Output &o = output();
	SwitcherLayout layout = switcher_layout(order.size(), o.width, o.height, 0);
	const wlr_box &tile = layout.tiles[3].box;
	click(tile.x + tile.width / 2.0, tile.y + tile.height / 2.0);
	check(!server->switcher.active(), "a click on an entry closed the panel");
	check(server->focus.focused_view() == order[3], std::format(
		"a click went to that window ({})", title_of(server->focus.focused_view())));
	return after(600);
}

// The focus keys are bound in canvas.conf (Ctrl+Alt+arrows): they have no
// default chords.
constexpr uint32_t ctrl_alt[] = {KEY_LEFTCTRL, KEY_LEFTALT};

Result back_to_the_first_desktop() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	point_at_first();
	output().goto_desktop(*server->canvas.desktops.find(desk_a));
	return after(600);
}

Result a_window_beside_it() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	open_window("six");
	return after(400);
}

Result tiled() {
	if (auto wait = wait_for(titled("six") != nullptr)) {
		return *wait;
	}
	chord(KEY_T, mods::super);
	return after(600);
}

Result focus_left_and_right() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	View *one = titled("one"), *six = titled("six");
	check(one->tiled && six->tiled, "both windows are tiles of the board");
	View *left = one->frame_rect().x < six->frame_rect().x ? one : six;
	View *right = left == one ? six : one;
	check(in_sight(left) && in_sight(right), "both tiles are on screen");
	server->focus.focus_view(left);
	chord(KEY_RIGHT, ctrl_alt);
	check(server->focus.focused_view() == right, std::format(
		"focus-right went to the tile on the right ({})", title_of(server->focus.focused_view())));
	check(stacked(right) == 0, "and raised it");
	chord(KEY_RIGHT, ctrl_alt);
	check(server->focus.focused_view() == right, "focus-right with nothing further right stays");
	chord(KEY_UP, ctrl_alt);
	check(server->focus.focused_view() == right, "focus-up with nothing above stays");
	chord(KEY_LEFT, ctrl_alt);
	check(server->focus.focused_view() == left, "focus-left went back to the tile on the left");
	chord(KEY_DOWN, ctrl_alt);
	check(server->focus.focused_view() == left, "focus-down with nothing below stays");
	return finish();
}

} // namespace

int main() {
	if (!begin("switcher", {})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	// The focus keys have no default chords, and F9 opens the switcher without a
	// modifier to hold: this run's canvas.conf binds them.
	mkdir_p(scratch() + "/xdg-config/wayland-canvas");
	write_file(scratch() + "/xdg-config/wayland-canvas/canvas.conf",
		"[shortcuts]\n"
		"window-switcher = Alt+Tab, F9\n"
		"focus-left = Ctrl+Alt+Left\n"
		"focus-right = Ctrl+Alt+Right\n"
		"focus-up = Ctrl+Alt+Up\n"
		"focus-down = Ctrl+Alt+Down\n");
	return run(options, {
		{"devices and first window", devices_and_first_window},
		{"second window", second_window},
		{"third window", third_window},
		{"a map stacks on top", a_map_stacks_on_top},
		{"a fullscreen raise stacks on top", a_fullscreen_raise_stacks_on_top},
		{"raise without the focus", raise_without_the_focus},
		{"second screen", second_screen},
		{"windows on the second screen", windows_on_the_second_screen},
		{"fifth window", fifth_window},
		{"a close stays on its screen", a_close_stays_on_its_screen},
		{"the focus stayed on the first screen", the_focus_stayed_on_the_first_screen},
		{"a minimize stays on its screen", a_minimize_stays_on_its_screen},
		{"going to a screen takes the last used", going_to_a_screen_takes_the_last_used},
		{"an unplugged screen gives up the focus", an_unplugged_screen_gives_up_the_focus},
		{"first desktop", first_desktop},
		{"second desktop", second_desktop},
		{"a quick Alt+Tab", a_quick_alt_tab},
		{"it came into sight", it_came_into_sight},
		{"Alt+Tab Tab", alt_tab_tab},
		{"Alt+Shift+Tab goes backwards", alt_shift_tab_goes_backwards},
		{"the panel opens", the_panel_opens},
		{"the panel is on screen", the_panel_is_on_screen},
		{"the screenshot shows it", the_screenshot_shows_it},
		{"Escape stays", escape_stays},
		{"a minimized window comes back", a_minimized_window_comes_back},
		{"a bare chord stays open", a_bare_chord_stays_open},
		{"a click goes", a_click_goes},
		{"back to the first desktop", back_to_the_first_desktop},
		{"a window beside it", a_window_beside_it},
		{"tiled", tiled},
		{"focus left and right", focus_left_and_right},
	});
}
