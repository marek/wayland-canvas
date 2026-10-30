// End-to-end scenario for the windows a login brings back
// (docs/intents/workspace/restore-at-login.md). The state a session left is
// written into the run's scratch before the compositor starts, which owns the
// session files as a login does: Desktop 1 and three windows of two apps, the
// desktop entries of which the scenario writes into its scratch data
// directory. The boxes app (the windows client, two windows) has one window
// at a saved box and one maximized; the foot app has one minimized. Topmost
// first, the window at the saved box has the focus.
//   (no argument)  the session the last one ended with, session.json.
//   saved          `restore = saved` in canvas.conf: saved-session.json comes
//                  back, and a session.json with another window does not.
//   off            `restore = off`: both files are there and nothing comes back.
// Each window comes back where it was saved, proven by the canvas, by the
// window list over the control socket and by a screenshot; and once the
// restore has ended the state is kept current again.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <format>
#include <json-glib/json-glib.h>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "canvas/desktop.h"
#include "core/config.h"
#include "core/fs.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/control.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "restore/saved_session.h"
#include "windows/placement.h"
#include "windows/view.h"

using namespace harness;

namespace {

enum class Choice { logout, saved, off };

constexpr const char *screen = "HEADLESS-1";
constexpr int screen_width = 1280, screen_height = 720;
constexpr int64_t saved_at = 1'780'000'000;

constexpr const char *boxes_app = "canvas.test.restore-boxes";
constexpr const char *foot_app = "canvas.test.restore-foot";
constexpr const char *placed_title = "boxes-1";
constexpr const char *maximized_title = "boxes-2";
constexpr const char *shelved_title = "shelf";
constexpr wlr_box placed_box{300, 200, 420, 260};
constexpr wlr_box maximized_box{120, 100, 300, 200};
constexpr wlr_box shelved_box{600, 300, 400, 240};
constexpr wlr_box decoy_box{50, 50, 300, 200};
// The windows client's solid colour, red, green and blue.
constexpr uint32_t client_rgb = 0x3366cc;
constexpr int frame_gap = 40; // clear of a window's frame, px

Choice choice = Choice::logout;

std::string state_file(const char *name) {
	return std::format("{}/{}/{}", std::getenv("XDG_STATE_HOME"), config::session_state_dir,
		name);
}

restore::SavedWindow saved_window(const char *app_id, const char *title, wlr_box box,
		WindowMode mode, bool minimized, bool focused) {
	return {.app_id = app_id, .title = title, .box = box, .mode = mode, .minimized = minimized,
		.focused = focused};
}

// Desktop 1 and the screen's view of it, as every login of this scenario
// finds them.
restore::SavedSession empty_session() {
	restore::SavedSession session;
	session.saved_at = saved_at;
	session.desktops.push_back({.number = 1, .frame = {0, 0, screen_width, screen_height},
		.scale = 1, .tiling = false});
	session.views.push_back({.output = screen,
		.camera = {.cx = screen_width / 2.0, .cy = screen_height / 2.0, .zoom = 1}});
	return session;
}

// Topmost first.
restore::SavedSession three_windows() {
	restore::SavedSession session = empty_session();
	session.windows = {
		saved_window(boxes_app, placed_title, placed_box, WindowMode::normal, false, true),
		saved_window(boxes_app, maximized_title, maximized_box, WindowMode::maximized, false,
			false),
		saved_window(foot_app, shelved_title, shelved_box, WindowMode::normal, true, false),
	};
	return session;
}

// What a session.json that must not come back holds.
restore::SavedSession decoy_window() {
	restore::SavedSession session = empty_session();
	session.windows = {
		saved_window(foot_app, "decoy", decoy_box, WindowMode::normal, false, true),
	};
	return session;
}

void write_state(const char *name, const restore::SavedSession &session) {
	mkdir_p(std::format("{}/{}", std::getenv("XDG_STATE_HOME"), config::session_state_dir));
	write_file(state_file(name), restore::to_json(session));
}

void write_entry(const std::string &directory, const char *app_id, std::string_view exec) {
	write_file(std::format("{}/{}.desktop", directory, app_id),
		std::format("[Desktop Entry]\nType=Application\nName={}\nExec={}\n", app_id, exec));
}

void write_files() {
	std::string applications = std::string(std::getenv("XDG_DATA_HOME")) + "/applications";
	mkdir_p(applications);
	write_entry(applications, boxes_app,
		std::format("{} --count=2 --prefix=boxes --app-id={}", std::getenv("CANVAS_WINDOWS_CLIENT"),
			boxes_app));
	write_entry(applications, foot_app,
		std::format("foot --app-id={} -T {} sleep 600", foot_app, shelved_title));
	switch (choice) {
	case Choice::logout:
		write_state(config::session_file, three_windows());
		break;
	case Choice::saved:
		write_state(config::session_file, decoy_window());
		write_state(config::saved_session_file, three_windows());
		break;
	case Choice::off:
		write_state(config::session_file, three_windows());
		write_state(config::saved_session_file, three_windows());
		break;
	}
	if (choice != Choice::logout) {
		std::string directory = std::string(std::getenv("XDG_CONFIG_HOME")) + "/wayland-canvas";
		mkdir_p(directory);
		write_file(directory + "/canvas.conf",
			std::format("[session]\nrestore = {}\n", choice == Choice::saved ? "saved" : "off"));
	}
}

std::expected<restore::SavedSession, std::string> saved_state(const char *file) {
	std::optional<std::string> text = fs::read_text_file(state_file(file));
	if (!text.has_value()) {
		return std::unexpected(std::format("there is no {}", file));
	}
	return restore::from_json(*text);
}

int mapped_windows() {
	return static_cast<int>(std::ranges::count_if(server->views,
		[](const View *view) { return view->mapped; }));
}

// The three windows are up, each in the place of its own; the restore ended
// when the last one mapped, so the focus is given.
bool all_back() {
	View *placed = titled(placed_title);
	return titled(maximized_title) != nullptr && titled(shelved_title) != nullptr
		&& placed != nullptr && server->focus.focused_view() == placed;
}

// What the `state` answer lists of a window.
struct WindowRow {
	std::string title, app_id, entry;
	bool minimized = false, focused = false;
};

std::vector<WindowRow> window_rows(std::string_view text) {
	std::vector<WindowRow> rows;
	JsonAnswer answer(text);
	JsonObject *state = answer.object();
	JsonArray *windows = state != nullptr ? json_object_get_array_member(state, "windows")
		: nullptr;
	for (guint i = 0; windows != nullptr && i < json_array_get_length(windows); i++) {
		JsonObject *row = json_array_get_object_element(windows, i);
		rows.push_back({.title = member_string(row, "title"),
			.app_id = member_string(row, "appId"), .entry = member_string(row, "entry"),
			.minimized = json_object_get_boolean_member(row, "minimized") != 0,
			.focused = json_object_get_boolean_member(row, "focused") != 0});
	}
	return rows;
}

const WindowRow *row_titled(const std::vector<WindowRow> &rows, std::string_view title) {
	auto found = std::ranges::find(rows, title, &WindowRow::title);
	return found != rows.end() ? &*found : nullptr;
}

bool is_client_colour(const Image &picture, Point at) {
	int x = static_cast<int>(std::lround(at.x)), y = static_cast<int>(std::lround(at.y));
	return x >= 0 && y >= 0 && x < picture.width() && y < picture.height()
		&& (picture.pixel(x, y) & 0xffffff) == client_rgb;
}

void check_one_desktop(std::string_view when) {
	const Desktop *desktop = server->canvas.desktops.by_number(1);
	check(server->canvas.desktops.size() == 1 && desktop != nullptr
			&& desktop->frame() == wlr_box{0, 0, screen_width, screen_height},
		std::format("{}: Desktop 1 alone, as saved", when));
}

Result the_windows_come_back() {
	if (auto wait = wait_for(all_back(), {.budget_ms = 30'000})) {
		return *wait;
	}
	check_one_desktop("after the restore");
	View *placed = titled(placed_title);
	View *maximized = titled(maximized_title);
	View *shelved = titled(shelved_title);
	check(mapped_windows() == 3, std::format("three windows, no more ({})", mapped_windows()));
	if (placed == nullptr || maximized == nullptr || shelved == nullptr) {
		return finish();
	}
	check(placed->content_box() == placed_box && placed->mode == WindowMode::normal
			&& !placed->minimized,
		std::format("the first window is at its saved box ({},{} {}x{})", placed->x, placed->y,
			placed->content_box().width, placed->content_box().height));
	std::optional<wlr_box> area = area_for(*maximized, WindowMode::maximized);
	check(maximized->mode == WindowMode::maximized && area.has_value(),
		"the second window is maximized");
	if (area.has_value()) {
		wlr_box want{area->x, area->y + maximized->deco.titlebar(), area->width,
			area->height - maximized->deco.titlebar()};
		check(maximized->content_box() == want,
			std::format("and fills the screen ({},{} {}x{})", maximized->x, maximized->y,
				maximized->content_box().width, maximized->content_box().height));
	}
	check(maximized->saved == maximized_box, "leaving maximized goes back to the saved box");
	check(shelved->minimized, "the third window is on the shelf");
	check(shelved->x == shelved_box.x && shelved->y == shelved_box.y,
		std::format("at its saved place ({},{})", shelved->x, shelved->y));
	// A client that is neither a restored one nor on desktop 1 would be a
	// window of its own: every window is on the desktop it was saved on.
	for (const View *view : {placed, maximized, shelved}) {
		const Desktop *desktop = server->canvas.desktop_of(*view);
		check(desktop != nullptr && desktop->number() == 1,
			std::format("{} is on Desktop 1", view->shell_title()));
	}
	check(server->views.size() == 3 && server->views[0] == placed
			&& server->views[1] == maximized && server->views[2] == shelved,
		"the stacking order is the saved one");
	check(server->focus.focused_view() == placed, "the focus is on the window that had it");
	check(!std::ranges::any_of(server->views, [](const View *view) {
		return view->x == decoy_box.x && view->y == decoy_box.y; }),
		"no window stands at the place of the session that was not chosen");
	run_msg("state", "", "state-windows");
	return after(300);
}

Result the_window_list_shows_them() {
	if (auto wait = wait_for(command_done("state-windows"))) {
		return *wait;
	}
	check(command_code("state-windows") == 0, "`msg state` answered");
	std::vector<WindowRow> rows = window_rows(command_out("state-windows"));
	check(rows.size() == 3, std::format("the window list has three windows ({})", rows.size()));
	const WindowRow *placed = row_titled(rows, placed_title);
	const WindowRow *maximized = row_titled(rows, maximized_title);
	const WindowRow *shelved = row_titled(rows, shelved_title);
	check(placed != nullptr && maximized != nullptr && shelved != nullptr,
		"each by its title");
	if (placed == nullptr || maximized == nullptr || shelved == nullptr) {
		return finish();
	}
	check(placed->app_id == boxes_app && maximized->app_id == boxes_app
			&& shelved->app_id == foot_app,
		"each of the app it was saved for");
	check(placed->entry == boxes_app && shelved->entry == foot_app,
		"named by the desktop entry of its app");
	check(placed->focused && !maximized->focused && !shelved->focused,
		"the focus is on the window that had it");
	check(!placed->minimized && !maximized->minimized && shelved->minimized,
		"only the third is minimized");
	return after(200);
}

Result the_screen_shows_them() {
	View *placed = titled(placed_title);
	if (placed == nullptr) {
		return finish();
	}
	// Inside the first window and the maximized one around it the client's
	// colour shows; the first window's title bar, standing above its box,
	// does not.
	wlr_box frame = frame_on_screen(*placed);
	Point inside = on_screen(*placed, placed_box.width / 2.0, placed_box.height / 2.0);
	Point around{static_cast<double>(frame.x - frame_gap), frame.y + frame.height / 2.0};
	Point bar = title_point(*placed);
	if (auto wait = shot_until("windows-back", [&](const Image &picture) {
			return is_client_colour(picture, inside) && is_client_colour(picture, around)
				&& !is_client_colour(picture, bar);
		})) {
		return *wait;
	}
	std::optional<Image> picture = read_shot("windows-back");
	check(picture.has_value(), "the screenshot was taken");
	if (picture.has_value()) {
		check(is_client_colour(*picture, inside), "the window at its saved box is on the screen");
		check(is_client_colour(*picture, around), "the maximized window fills the screen behind it");
		check(!is_client_colour(*picture, bar), "the first window's title bar is at the box");
	}
	return after(200);
}

// The restore is over: the state is kept current again, with the windows it
// brought back.
Result the_state_is_kept_again() {
	auto state = saved_state(config::session_file);
	if (auto wait = wait_for(state.has_value() && state->windows.size() == 3
			&& state->windows[0].title == placed_title, {.budget_ms = 20'000})) {
		return *wait;
	}
	check(state.has_value() && state->windows.size() == 3,
		"session.json lists the three windows again once the restore is over");
	if (state.has_value() && state->windows.size() == 3) {
		check(state->windows[0].title == placed_title && state->windows[0].focused,
			"the first window on top, with the focus");
		check(state->windows[1].mode == WindowMode::maximized
				&& state->windows[1].box == maximized_box,
			"the maximized one with the box it restores to");
		check(state->windows[2].minimized, "and the minimized one");
	}
	return finish();
}

Result nothing_has_come_back_yet() {
	return after(4000);
}

Result nothing_comes_back() {
	check(!server->session_keeper.brought_back().has_value(),
		"`restore = off` brings back no session");
	check(server->toplevels.empty() && mapped_windows() == 0, "no app was reopened");
	check_one_desktop("with restore off");
	check(file_exists(state_file(config::saved_session_file)),
		"the saved session is still there for a later choice");
	return finish();
}

} // namespace

int main(int argc, char **argv) {
	if (argc > 1 && std::strcmp(argv[1], "saved") == 0) {
		choice = Choice::saved;
	} else if (argc > 1 && std::strcmp(argv[1], "off") == 0) {
		choice = Choice::off;
	}
	const char *name = choice == Choice::saved ? "restorewindows-saved"
		: choice == Choice::off ? "restorewindows-off" : "restorewindows";
	if (!begin(name, {"CANVAS_WINDOWS_CLIENT"})) {
		return 2;
	}
	// Before the server starts: it reads the entries, the files and the
	// choice at start-up.
	scratch_env("XDG_DATA_HOME", "xdg-data");
	write_files();
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	options.own_session_files = true;
	std::vector<Step> steps;
	if (choice == Choice::off) {
		steps.push_back({"nothing has come back yet", nothing_has_come_back_yet});
		steps.push_back({"nothing comes back", nothing_comes_back});
	} else {
		steps.push_back({"the windows come back", the_windows_come_back});
		steps.push_back({"the window list shows them", the_window_list_shows_them});
		steps.push_back({"the screen shows them", the_screen_shows_them});
		steps.push_back({"the state is kept again", the_state_is_kept_again});
	}
	return run(options, std::move(steps));
}
