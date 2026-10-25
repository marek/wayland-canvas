// End-to-end scenario for a crowded desktop: seventy windows from one client
// are all tiled by a board and all carried by a combine, the minimized ones
// too, and a minimized window combined into a tiled desktop joins its board
// when it is restored. The compositor under test is the real one.
#include <algorithm>
#include <cstring>
#include <format>
#include <linux/input-event-codes.h>
#include <string_view>
#include <vector>
#include "canvas/desktop.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr int crowd_size = 70; // more than any fixed limit a pass over the windows might keep

Child crowd, extra; // the windows clients
std::vector<View *> minimized; // the crowd's windows put on the shelf

Desktop *desk(int number) {
	return server->canvas.desktops.by_number(number);
}

// The mapped windows whose title begins with `prefix`.
std::vector<View *> named(std::string_view prefix) {
	std::vector<View *> found;
	for (View *view : server->views) {
		const char *title = view->shell_title();
		if (view->mapped && title != nullptr && std::string_view{title}.starts_with(prefix)) {
			found.push_back(view);
		}
	}
	return found;
}

bool centred_in(const Desktop &desktop, const View &view) {
	Rect frame = view.frame_rect();
	return desktop.contains(frame.cx(), frame.cy());
}

long standing_in(const Desktop &desktop, const std::vector<View *> &views) {
	return std::ranges::count_if(views, [&](View *view) { return centred_in(desktop, *view); });
}

Result the_crowd_opens() {
	attach_pointer();
	attach_keyboard();
	check(crowd.start_client("CANVAS_WINDOWS_CLIENT",
			{std::format("--count={}", crowd_size), "--prefix=crowd"}),
		"the windows client started");
	return after(600);
}

Result the_crowd_is_on_desktop_1() {
	if (auto wait = wait_for(crowd.said_line(std::format("MAPPED {}", crowd_size)),
			{.budget_ms = 20'000})) {
		return *wait;
	}
	std::vector<View *> windows = named("crowd-");
	check(static_cast<int>(windows.size()) == crowd_size,
		std::format("{} windows mapped ({})", crowd_size, windows.size()));
	check(standing_in(*desk(1), windows) == crowd_size, "every one of them stands on Desktop 1");
	chord(KEY_T, mods::super); // tiling on
	return after(900);
}

// A board holds every window of its desktop, not the first sixty-four.
Result the_board_took_them_all() {
	std::vector<View *> windows = named("crowd-");
	long tiled = std::ranges::count_if(windows, [](View *view) {
		return view->tiled && view->board_seat.has_value();
	});
	check(desk(1)->tiling() && tiled == crowd_size,
		std::format("Super+T tiled all {} windows ({} are)", crowd_size, tiled));
	chord(KEY_T, mods::super); // and off again
	return after(600);
}

Result tiling_is_off_again() {
	std::vector<View *> windows = named("crowd-");
	long loose = std::ranges::count_if(windows, [](View *view) {
		return !view->tiled && !view->board_seat.has_value();
	});
	check(!desk(1)->tiling() && loose == crowd_size,
		std::format("Super+T again let all {} go ({} are loose)", crowd_size, loose));
	// Three of them away on the shelf, one of them the topmost.
	minimized.clear();
	for (std::size_t i : {std::size_t{0}, windows.size() / 2, windows.size() - 1}) {
		windows[i]->set_minimized(true);
		minimized.push_back(windows[i]);
	}
	chord(KEY_2, mods::super); // makes Desktop 2 and goes there
	return after(900);
}

// The crowd of Desktop 1 is combined into Desktop 2: the minimized windows
// are carried with the rest, and each is where Desktop 2 will show it.
Result combined_with_the_shelf() {
	if (auto wait = wait_for(desk(2) != nullptr && settled())) {
		return *wait;
	}
	Desktop *d1 = desk(1), *d2 = desk(2);
	check(d1 != nullptr && d2 != nullptr, "Desktops 1 and 2 exist");
	server->canvas.combine(d2->id(), d1->id(), d1->frame());
	std::vector<View *> windows = named("crowd-");
	check(desk(1) == nullptr, "Desktop 1 was combined away");
	check(standing_in(*desk(2), windows) == crowd_size,
		std::format("all {} windows stand on Desktop 2 ({} do)", crowd_size,
			standing_in(*desk(2), windows)));
	long shelf = std::ranges::count_if(minimized, [&](View *view) {
		return view->minimized && centred_in(*desk(2), *view);
	});
	check(shelf == static_cast<long>(minimized.size()),
		std::format("the {} minimized windows were carried with the rest ({} were)",
			minimized.size(), shelf));
	return after(300);
}

// A minimized window combined into a tiled desktop joins its board when it
// is restored, not before.
Result a_tiled_desktop_and_a_shelf() {
	chord(KEY_T, mods::super); // Desktop 2 tiled
	chord(KEY_3, mods::super); // makes Desktop 3 and goes there
	return after(900);
}

Result a_few_windows_on_desktop_3() {
	if (auto wait = wait_for(desk(3) != nullptr && desk(2)->tiling() && settled())) {
		return *wait;
	}
	check(extra.start_client("CANVAS_WINDOWS_CLIENT", {"--count=3", "--prefix=extra"}),
		"a second windows client started");
	return after(600);
}

Result one_of_them_goes_on_the_shelf() {
	if (auto wait = wait_for(extra.said_line("MAPPED 3"))) {
		return *wait;
	}
	std::vector<View *> windows = named("extra-");
	check(windows.size() == 3 && standing_in(*desk(3), windows) == 3,
		"three windows stand on Desktop 3");
	windows.front()->set_minimized(true);
	Desktop *d2 = desk(2), *d3 = desk(3);
	server->canvas.combine(d2->id(), d3->id(), d3->frame());
	return after(600);
}

Result the_shelf_joins_when_restored() {
	std::vector<View *> windows = named("extra-");
	View *away = nullptr;
	for (View *view : windows) {
		if (view->minimized) {
			away = view;
		}
	}
	check(away != nullptr && centred_in(*desk(2), *away),
		"the minimized window was carried into Desktop 2");
	check(away != nullptr && !away->tiled && !away->board_seat.has_value(),
		"and holds no slice of its board while it is away");
	long joined = std::ranges::count_if(windows, [](View *view) {
		return view->tiled && view->board_seat.has_value();
	});
	check(joined == 2, std::format("the two others joined the board ({})", joined));
	if (away != nullptr) {
		away->set_minimized(false);
		check(away->tiled && away->board_seat.has_value(),
			"restored, it joined the board of the tiled desktop");
	}
	return finish();
}

} // namespace

int main() {
	if (!begin("boards", {"CANVAS_WINDOWS_CLIENT"})) {
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"the crowd opens", the_crowd_opens},
		{"the crowd is on Desktop 1", the_crowd_is_on_desktop_1},
		{"the board took them all", the_board_took_them_all},
		{"tiling is off again", tiling_is_off_again},
		{"combined with the shelf", combined_with_the_shelf},
		{"a tiled desktop and a shelf", a_tiled_desktop_and_a_shelf},
		{"a few windows on Desktop 3", a_few_windows_on_desktop_3},
		{"one of them goes on the shelf", one_of_them_goes_on_the_shelf},
		{"the shelf joins when restored", the_shelf_joins_when_restored},
	});
}
