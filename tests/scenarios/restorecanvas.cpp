// End-to-end scenario for the desktops and views a login brings back
// (docs/intents/workspace/restore-at-login.md). A session.json is written
// into the run's scratch state before the compositor starts, which owns the
// session files as a login does: three desktops (numbers 3, 1 and 2 from the
// top, the first at scale 2 and tiled) and the views of two screens by name.
//   (no argument)  both screens: the first is up at start-up and the second
//                  plugged in later; each gets its saved view, and the desktops
//                  are as saved, none made for either screen. A third screen
//                  with no saved view starts as a new one: today's initial view
//                  on a desktop of its own.
//   one            only the first screen: it gets its view, the second's is
//                  skipped, and all three desktops stay on the canvas.
//   none           no file: Desktop 1 alone, the first screen at its initial
//                  view.
// The state over the control socket shows each desktop's number and frame and
// each screen's view; a desktop's scale and tiling are read off the canvas.
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <json-glib/json-glib.h>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "canvas/desktop.h"
#include "core/box.h"
#include "core/config.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/control.h"
#include "harness/files.h"
#include "harness/run.h"
#include "platform/output.h"
#include "restore/saved_session.h"

using namespace harness;

namespace {

enum class Screens { two, one, none };

constexpr const char *first_screen = "HEADLESS-1";
constexpr const char *second_screen = "HEADLESS-2";
constexpr int64_t saved_at = 1'780'000'000;
constexpr double position_tolerance = 0.01;

struct DesktopRow {
	int number;
	wlr_box frame;
	double scale;
	bool tiling;
};

struct ViewRow {
	std::string output;
	Rect view; // what the screen shows, in canvas pixels
};

// Topmost first. The first screen's view rests on Desktop 3, the second's on
// Desktop 2; Desktop 1 is where a screen starts out without a saved view.
constexpr DesktopRow saved_desktops[] = {
	{.number = 3, .frame = {0, 1000, 640, 360}, .scale = 2, .tiling = true},
	{.number = 1, .frame = {0, 0, 1280, 720}, .scale = 1, .tiling = false},
	{.number = 2, .frame = {3000, 0, 640, 480}, .scale = 1, .tiling = false},
};
constexpr Camera first_view{.cx = 320, .cy = 1180, .zoom = 2};
constexpr Camera second_view{.cx = 3320, .cy = 240, .zoom = 1};
constexpr int first_width = 1280, first_height = 720;
constexpr Camera first_initial_view{.cx = first_width / 2.0, .cy = first_height / 2.0, .zoom = 1};
constexpr int second_width = 640, second_height = 480;
constexpr int third_width = 800, third_height = 600;

Screens screens = Screens::two;

// What the canvas and the control socket should show at the moment.
std::vector<DesktopRow> expected_desktops;
std::vector<ViewRow> expected_views;

void write_saved_session() {
	restore::SavedSession session;
	session.saved_at = saved_at;
	for (const DesktopRow &desktop : saved_desktops) {
		session.desktops.push_back({.number = desktop.number, .frame = desktop.frame,
			.scale = desktop.scale, .tiling = desktop.tiling});
	}
	session.views.push_back({.output = first_screen, .camera = first_view});
	session.views.push_back({.output = second_screen, .camera = second_view});
	std::string directory = std::format("{}/{}", std::getenv("XDG_STATE_HOME"),
		config::session_state_dir);
	mkdir_p(directory);
	write_file(std::format("{}/{}", directory, config::session_file), restore::to_json(session));
}

std::string numbers_of(const std::vector<DesktopRow> &desktops) {
	std::string text;
	for (const DesktopRow &desktop : desktops) {
		text += std::format("{}{}", text.empty() ? "" : ",", desktop.number);
	}
	return text;
}

std::string standing_numbers() {
	std::string text;
	for (const Desktop &desktop : server->canvas.desktops.all()) {
		text += std::format("{}{}", text.empty() ? "" : ",", desktop.number());
	}
	return text;
}

Output *screen_named(std::string_view name) {
	for (const std::unique_ptr<Output> &output : server->outputs) {
		if (name == output->wlr->name) {
			return output.get();
		}
	}
	return nullptr;
}

// The desktops on the canvas: the numbers topmost first, and each one's
// frame, scale and tiling.
void check_canvas_desktops(std::string_view when) {
	check(standing_numbers() == numbers_of(expected_desktops),
		std::format("{}: the desktops are numbered {} topmost first (expected {})", when,
			standing_numbers(), numbers_of(expected_desktops)));
	for (const DesktopRow &want : expected_desktops) {
		const Desktop *desktop = server->canvas.desktops.by_number(want.number);
		if (desktop == nullptr) {
			check(false, std::format("{}: Desktop {} exists", when, want.number));
			continue;
		}
		check(desktop->frame() == want.frame,
			std::format("{}: Desktop {} is framed as expected ({},{} {}x{})", when, want.number,
				desktop->frame().x, desktop->frame().y, desktop->frame().width,
				desktop->frame().height));
		check(desktop->scale() == want.scale,
			std::format("{}: Desktop {} is at scale {}", when, want.number, desktop->scale()));
		check(desktop->tiling() == want.tiling,
			std::format("{}: Desktop {} is {}", when, want.number,
				desktop->tiling() ? "tiled" : "not tiled"));
	}
}

// A screen's camera on the canvas.
void check_canvas_view(std::string_view name, const Camera &want, std::string_view when) {
	Output *screen = screen_named(name);
	check(screen != nullptr, std::format("{}: {} is up", when, name));
	if (screen == nullptr) {
		return;
	}
	const Camera &got = screen->camera.current();
	check(got == want, std::format("{}: {} looks at {:.1f},{:.1f} at zoom {}", when, name,
		got.cx, got.cy, got.zoom));
}

// What the `state` answer says of the desktops and the screens' views, in the
// order of expected_desktops; empty when it is as expected.
std::string state_mismatch(std::string_view text) {
	JsonAnswer answer(text);
	JsonObject *state = answer.object();
	if (state == nullptr) {
		return "the answer is no JSON object";
	}
	JsonArray *desktops = json_object_get_array_member(state, "desktops");
	JsonArray *outputs = json_object_get_array_member(state, "outputs");
	if (desktops == nullptr || outputs == nullptr) {
		return "the answer has no desktops or outputs";
	}
	if (json_array_get_length(desktops) != expected_desktops.size()) {
		return std::format("{} desktops, expected {}", json_array_get_length(desktops),
			expected_desktops.size());
	}
	for (guint i = 0; i < expected_desktops.size(); i++) {
		JsonObject *row = json_array_get_object_element(desktops, i);
		const DesktopRow &want = expected_desktops[i];
		wlr_box got{static_cast<int>(json_object_get_int_member(row, "x")),
			static_cast<int>(json_object_get_int_member(row, "y")),
			static_cast<int>(json_object_get_int_member(row, "width")),
			static_cast<int>(json_object_get_int_member(row, "height"))};
		if (json_object_get_int_member(row, "number") != want.number || !(got == want.frame)) {
			return std::format("desktop {} of the list is number {} at {},{} {}x{}", i,
				json_object_get_int_member(row, "number"), got.x, got.y, got.width, got.height);
		}
	}
	if (json_array_get_length(outputs) != expected_views.size()) {
		return std::format("{} outputs, expected {}", json_array_get_length(outputs),
			expected_views.size());
	}
	for (guint i = 0; i < expected_views.size(); i++) {
		JsonObject *row = json_array_get_object_element(outputs, i);
		const ViewRow &want = expected_views[i];
		JsonObject *view = json_object_get_object_member(row, "view");
		if (member_string(row, "name") != want.output || view == nullptr) {
			return std::format("output {} of the list is {}", i, member_string(row, "name"));
		}
		Rect got{json_object_get_double_member(view, "x"), json_object_get_double_member(view, "y"),
			json_object_get_double_member(view, "width"),
			json_object_get_double_member(view, "height")};
		if (std::abs(got.x - want.view.x) > position_tolerance
				|| std::abs(got.y - want.view.y) > position_tolerance
				|| std::abs(got.w - want.view.w) > position_tolerance
				|| std::abs(got.h - want.view.h) > position_tolerance) {
			return std::format("{} shows {:.1f},{:.1f} {:.1f}x{:.1f}, expected {:.1f},{:.1f} "
				"{:.1f}x{:.1f}", want.output, got.x, got.y, got.w, got.h, want.view.x,
				want.view.y, want.view.w, want.view.h);
		}
	}
	return {};
}

Result state_answered(const char *name, std::string_view when) {
	if (auto wait = wait_for(command_done(name))) {
		return *wait;
	}
	std::string out = command_out(name);
	std::string problem = state_mismatch(out);
	check(command_code(name) == 0 && problem.empty(),
		std::format("{}: `msg state` shows the desktops and views ({})", when,
			problem.empty() ? "as expected" : problem));
	return after(200);
}

Result the_first_screen_comes_up_restored() {
	if (screens == Screens::none) {
		expected_desktops = {{.number = 1, .frame = {0, 0, first_width, first_height},
			.scale = 1, .tiling = false}};
		expected_views = {{first_screen, first_initial_view.viewport(first_width, first_height)}};
		check_canvas_view(first_screen, first_initial_view, "start-up");
	} else {
		expected_desktops.assign(std::begin(saved_desktops), std::end(saved_desktops));
		expected_views = {{first_screen, first_view.viewport(first_width, first_height)}};
		check_canvas_view(first_screen, first_view, "start-up");
	}
	check(server->outputs.size() == 1 && std::string_view{output().wlr->name} == first_screen
			&& output().width == first_width && output().height == first_height,
		"one headless screen is up, 1280 x 720");
	check_canvas_desktops("start-up");
	run_msg("state", "", "state-first");
	return after(300);
}

Result the_state_shows_it() {
	return state_answered("state-first", "start-up");
}

Result the_second_screen_is_plugged_in() {
	check(add_output(second_width, second_height) != nullptr, "a second screen was plugged in");
	return after(500);
}

Result the_second_screen_gets_its_view() {
	if (auto wait = wait_for(server->outputs.size() == 2, {.budget_ms = 5000})) {
		return *wait;
	}
	check(screen_named(second_screen) != nullptr
			&& screen_named(second_screen)->width == second_width,
		"the second screen is HEADLESS-2, 640 x 480");
	expected_views.push_back({second_screen, second_view.viewport(second_width, second_height)});
	check_canvas_view(second_screen, second_view, "plugged in");
	check_canvas_view(first_screen, first_view, "plugged in");
	// Its initial box held no desktop, and still none is made for it.
	check_canvas_desktops("plugged in");
	run_msg("state", "", "state-second");
	return after(300);
}

Result the_state_shows_both() {
	return state_answered("state-second", "plugged in");
}

// A screen with no saved view starts as a new one: its layout box at 100 %,
// on a desktop of its own.
Result a_third_screen_starts_as_new() {
	check(add_output(third_width, third_height) != nullptr, "a third screen was plugged in");
	return after(500);
}

Result the_third_screen_has_no_saved_view() {
	if (auto wait = wait_for(server->outputs.size() == 3, {.budget_ms = 5000})) {
		return *wait;
	}
	Output &third = *server->outputs.back();
	check(third.width == third_width && third.lx == first_width + second_width,
		"the third screen lies right of the second");
	Camera initial{.cx = third.lx + third.width / 2.0, .cy = third.ly + third.height / 2.0,
		.zoom = 1};
	check(third.camera.current() == initial, "its view starts at its layout box at 100 %");
	expected_desktops.insert(expected_desktops.begin(),
		{.number = 4, .frame = {third.lx, third.ly, third.width, third.height}, .scale = 1,
			.tiling = false});
	check_canvas_desktops("a screen with no saved view");
	check_canvas_view(first_screen, first_view, "a screen with no saved view");
	check_canvas_view(second_screen, second_view, "a screen with no saved view");
	return finish();
}

Result the_view_of_a_missing_screen_is_skipped() {
	check(screen_named(second_screen) == nullptr, "the second screen is not plugged in");
	// The desktops of the screen that is not there stay on the canvas.
	check_canvas_desktops("a missing screen");
	check(server->canvas.desktops.by_number(2) != nullptr, "Desktop 2, which it showed, stays");
	return finish();
}

} // namespace

int main(int argc, char **argv) {
	if (argc > 1 && std::strcmp(argv[1], "one") == 0) {
		screens = Screens::one;
	} else if (argc > 1 && std::strcmp(argv[1], "none") == 0) {
		screens = Screens::none;
	}
	const char *name = screens == Screens::one ? "restorecanvas-one"
		: screens == Screens::none ? "restorecanvas-none" : "restorecanvas";
	if (!begin(name, {"WAYLAND_CANVAS_BIN"})) {
		return 2;
	}
	if (screens != Screens::none) {
		write_saved_session();
	}
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	options.own_session_files = true;
	std::vector<Step> steps{
		{"the first screen comes up", the_first_screen_comes_up_restored},
		{"the state shows it", the_state_shows_it},
	};
	switch (screens) {
	case Screens::two:
		steps.push_back({"the second screen is plugged in", the_second_screen_is_plugged_in});
		steps.push_back({"the second screen gets its view", the_second_screen_gets_its_view});
		steps.push_back({"the state shows both", the_state_shows_both});
		steps.push_back({"a third screen starts as new", a_third_screen_starts_as_new});
		steps.push_back({"the third screen has no saved view",
			the_third_screen_has_no_saved_view});
		break;
	case Screens::one:
		steps.push_back({"the view of a missing screen is skipped",
			the_view_of_a_missing_screen_is_skipped});
		break;
	case Screens::none:
		break;
	}
	return run(options, std::move(steps));
}
