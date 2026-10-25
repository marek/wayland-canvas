// End-to-end scenario for window switching and focus, with real foot windows
// on two outputs: the stacking order's one owner (a map, a fullscreen raise and
// a raise through Focus), the focus after a close or a minimize, going to a
// desktop, and an unplugged screen.
#include <format>
#include <linux/input-event-codes.h>
#include "core/box.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/devices.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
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
	return finish();
}

} // namespace

int main() {
	if (!begin("switcher", {})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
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
	});
}
