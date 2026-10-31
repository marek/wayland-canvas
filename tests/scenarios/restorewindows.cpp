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
//   places         what the rest of a restore places: Desktop 2, tiled, with
//                  two windows seated in its halves; a window saved fullscreen
//                  over the others of Desktop 1, which takes a desktop of its
//                  own; an X11 window (the class its entry goes by) among
//                  them; the stacking order and the focus saved.
//   late           a window saved fullscreen over another one, whose client
//                  sends its first commit at once and its first buffer only
//                  after the restore's wait (config::restore_wait_ms) has
//                  lapsed: the restore ends with the window claimed and
//                  unmapped, and the window still takes a desktop of its own
//                  when it maps. Runs past that wait, about 70 s.
//   timer          the restore's timer cannot be made, as in a process out of
//                  file descriptors: the restore ends at once and holds
//                  nothing, where it would have waited for ever.
// Each window comes back where it was saved, proven by the canvas, by the
// window list over the control socket and by a screenshot; and once the
// restore has ended the state is kept current again.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <expected>
#include <format>
#include <json-glib/json-glib.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>
#include <wayland-server-core.h>
#include "canvas/desktop.h"
#include "core/box.h"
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

// The `timer` variant refuses the one timer the window restore asks for, as an
// event loop out of file descriptors does: the timer is told apart by the
// restore it carries, and every other timer passes through to the library's.
static bool refuse_restore_timer = false;
static bool timer_refused = false;

extern "C" wl_event_source *wl_event_loop_add_timer(wl_event_loop *loop,
		wl_event_loop_timer_func_t func, void *data) {
	static const auto real = reinterpret_cast<decltype(&wl_event_loop_add_timer)>(
		dlsym(RTLD_NEXT, "wl_event_loop_add_timer"));
	if (refuse_restore_timer && server.has_value() && data == &server->window_restore) {
		timer_refused = true;
		return nullptr;
	}
	return real(loop, func, data);
}

namespace {

enum class Choice { logout, saved, off, places, late, timer };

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

// The places variant: the windows client's four windows and an X11 window,
// topmost first x11, left, placed, fullscreen, right.
constexpr const char *x11_app = "canvas-x11"; // the class x11-client gives its window
constexpr const char *x11_title = "x11-restored";
constexpr const char *fullscreen_title = "boxes-2";
constexpr const char *left_title = "boxes-3";
constexpr const char *right_title = "boxes-4";
constexpr int boxes_in_places = 4;
constexpr int tiled_number = 2;
constexpr wlr_box tiled_frame{1480, 0, screen_width, screen_height};
constexpr Slice left_half{0, 0, 0.5, 1}, right_half{0.5, 0, 1, 1};
constexpr wlr_box x11_box{800, 150, 300, 200};
constexpr wlr_box fullscreen_box{150, 500, 400, 180};
// The seated windows' boxes are not where their slices are: the seat decides.
constexpr wlr_box left_box{1500, 40, 300, 200};
constexpr wlr_box right_box{1900, 300, 300, 200};
constexpr uint32_t x11_rgb = 0xc04040; // x11-client's default window colour

// The late variant: the windows client's window of the boxes app, at its
// saved box with the focus, and a window of an app of its own saved
// fullscreen over it, whose first buffer comes late.
constexpr const char *late_app = "canvas.test.restore-late";
constexpr const char *late_title = "late-1";
constexpr uint32_t late_rgb = 0xcc6633;
// How long after the client's start its first buffer is held back: past the
// restore's wait, which starts with the compositor, by a margin the
// scenario's own steps read the restore's end in.
constexpr int late_hold_ms = config::restore_wait_ms + 5'000;

Choice choice = Choice::logout;

// The late and timer variants both save the late window's session: with the
// restore's timer gone, its window is what the restore would wait for.
bool late_data() {
	return choice == Choice::late || choice == Choice::timer;
}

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

// Topmost first, the X11 window with the focus.
restore::SavedSession places_session() {
	restore::SavedSession session = empty_session();
	session.desktops.push_back({.number = tiled_number, .frame = tiled_frame, .scale = 1,
		.tiling = true});
	restore::SavedWindow left = saved_window(boxes_app, left_title, left_box, WindowMode::normal,
		false, false);
	left.seat = restore::SavedSeat{.desktop = tiled_number, .slice = left_half};
	restore::SavedWindow right = saved_window(boxes_app, right_title, right_box,
		WindowMode::normal, false, false);
	right.seat = restore::SavedSeat{.desktop = tiled_number, .slice = right_half};
	session.windows = {
		saved_window(x11_app, x11_title, x11_box, WindowMode::normal, false, true),
		left,
		saved_window(boxes_app, placed_title, placed_box, WindowMode::normal, false, false),
		saved_window(boxes_app, fullscreen_title, fullscreen_box, WindowMode::fullscreen, false,
			false),
		right,
	};
	return session;
}

// Topmost first; the first window has the focus, the fullscreen one is the
// window the restore does not wait out.
restore::SavedSession late_session() {
	restore::SavedSession session = empty_session();
	session.windows = {
		saved_window(late_app, late_title, fullscreen_box, WindowMode::fullscreen, false, false),
		saved_window(boxes_app, placed_title, placed_box, WindowMode::normal, false, true),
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

// Where an app's entry, through the script below, notes the environment the
// app was started in.
std::string env_file(const char *app_id) {
	return std::format("{}/{}.env", scratch(), app_id);
}

std::string recording_env(const char *app_id, std::string_view command) {
	return std::format("{}/record-env {} {}", scratch(), env_file(app_id), command);
}

void write_files() {
	write_script(scratch() + "/record-env",
		"#!/bin/sh\nout=$1\nshift\n"
		"printf '%s\\n%s\\n' \"$XDG_CURRENT_DESKTOP\" \"$WAYLAND_DISPLAY\" > \"$out\"\n"
		"exec \"$@\"\n");
	std::string applications = std::string(std::getenv("XDG_DATA_HOME")) + "/applications";
	mkdir_p(applications);
	write_entry(applications, boxes_app,
		recording_env(boxes_app,
			std::format("{} --count={} --prefix=boxes --app-id={}",
				std::getenv("CANVAS_WINDOWS_CLIENT"),
				choice == Choice::places ? boxes_in_places : late_data() ? 1 : 2,
				boxes_app)));
	write_entry(applications, foot_app,
		recording_env(foot_app,
			std::format("foot --app-id={} -T {} sleep 600", foot_app, shelved_title)));
	if (choice == Choice::places) {
		write_entry(applications, x11_app,
			std::format("{} --size={}x{} --title={}", std::getenv("CANVAS_X11_CLIENT"),
				x11_box.width, x11_box.height, x11_title));
	}
	if (late_data()) {
		write_entry(applications, late_app,
			recording_env(late_app,
				std::format("{} --prefix=late --colour={:06x} --app-id={} --hold-map={}",
					std::getenv("CANVAS_WINDOWS_CLIENT"), late_rgb, late_app, late_hold_ms)));
	}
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
	case Choice::places:
		write_state(config::session_file, places_session());
		break;
	case Choice::late:
	case Choice::timer:
		write_state(config::session_file, late_session());
		break;
	}
	if (choice == Choice::saved || choice == Choice::off) {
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
	std::optional<long long> desktop;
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
			.desktop = member_int(row, "desktop"),
			.minimized = json_object_get_boolean_member(row, "minimized") != 0,
			.focused = json_object_get_boolean_member(row, "focused") != 0});
	}
	return rows;
}

const WindowRow *row_titled(const std::vector<WindowRow> &rows, std::string_view title) {
	auto found = std::ranges::find(rows, title, &WindowRow::title);
	return found != rows.end() ? &*found : nullptr;
}

bool is_colour(const Image &picture, Point at, uint32_t rgb) {
	int x = static_cast<int>(std::lround(at.x)), y = static_cast<int>(std::lround(at.y));
	return x >= 0 && y >= 0 && x < picture.width() && y < picture.height()
		&& (picture.pixel(x, y) & 0xffffff) == rgb;
}

bool is_client_colour(const Image &picture, Point at) {
	return is_colour(picture, at, client_rgb);
}

void check_one_desktop(std::string_view when) {
	const Desktop *desktop = server->canvas.desktops.by_number(1);
	check(server->canvas.desktops.size() == 1 && desktop != nullptr
			&& desktop->frame() == wlr_box{0, 0, screen_width, screen_height},
		std::format("{}: Desktop 1 alone, as saved", when));
}

// Each reopened app was started in the session's environment: the desktop
// name every client sees and this compositor's display.
void check_started_in_the_session() {
	const char *display = std::getenv("WAYLAND_DISPLAY");
	const std::string want = std::format("{}\n{}\n", config::desktop_names,
		display != nullptr ? display : "");
	for (const char *app : {boxes_app, foot_app}) {
		std::string got = read_text(env_file(app));
		const bool same = got == want;
		std::ranges::replace(got, '\n', ' ');
		check(same, std::format("{} started with this session's XDG_CURRENT_DESKTOP and "
			"WAYLAND_DISPLAY (got \"{}\")", app, got));
	}
}

Result the_windows_come_back() {
	if (auto wait = wait_for(all_back(), {.budget_ms = 30'000})) {
		return *wait;
	}
	check_one_desktop("after the restore");
	check_started_in_the_session();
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

// The restore asked for its timer and was refused it: with nothing to end it,
// it ends at once, and nothing holds the state.
Result the_restore_ends_at_once() {
	check(timer_refused, "the restore asked for its timer and was refused it");
	check(!server->window_restore.active(), "the restore ended at once");
	check(server->window_restore.waiting().empty(), "and waits for no app");
	check(server->session_keeper.save_now().has_value(), "the state is kept current: nothing holds it");
	return finish();
}

// Every window of the places session is up and the restore has ended: it
// leaves the focus alone until the last window is back.
bool places_back() {
	View *x11 = titled(x11_title);
	return x11 != nullptr && titled(placed_title) != nullptr
		&& titled(fullscreen_title) != nullptr && titled(left_title) != nullptr
		&& titled(right_title) != nullptr && server->focus.focused_view() == x11;
}

bool overlap(const wlr_box &a, const wlr_box &b) {
	wlr_box meet;
	return wlr_box_intersection(&meet, &a, &b);
}

Result the_places_come_back() {
	if (auto wait = wait_for(places_back(), {.budget_ms = 30'000})) {
		return *wait;
	}
	View *x11 = titled(x11_title);
	View *placed = titled(placed_title);
	View *fullscreen = titled(fullscreen_title);
	View *left = titled(left_title);
	View *right = titled(right_title);
	Desktop *first = server->canvas.desktops.by_number(1);
	Desktop *tiled = server->canvas.desktops.by_number(tiled_number);
	check(x11 != nullptr && placed != nullptr && fullscreen != nullptr && left != nullptr
			&& right != nullptr && first != nullptr && tiled != nullptr,
		"the five windows and both saved desktops are there");
	if (x11 == nullptr || placed == nullptr || fullscreen == nullptr || left == nullptr
			|| right == nullptr || first == nullptr || tiled == nullptr) {
		return finish();
	}
	check(first->frame() == wlr_box{0, 0, screen_width, screen_height} && !first->tiling()
			&& tiled->frame() == tiled_frame && tiled->scale() == 1 && tiled->tiling(),
		"the desktops are as saved, the second tiled");
	check(server->canvas.desktop_of(*x11) == first && x11->content_box() == x11_box
			&& x11->mode == WindowMode::normal,
		std::format("the X11 window is at its saved box on Desktop 1 ({},{} {}x{})", x11->x,
			x11->y, x11->content_box().width, x11->content_box().height));
	check(server->canvas.desktop_of(*placed) == first && placed->content_box() == placed_box,
		"the first window of the boxes app is at its saved box on Desktop 1");
	for (auto [view, slice, title] : {std::tuple{left, left_half, left_title},
			std::tuple{right, right_half, right_title}}) {
		wlr_box slot = box_snapped(slice_box(rect_of_box(tiled->frame()), slice, config::tile_gap));
		check(server->canvas.desktop_of(*view) == tiled && view->board_seat.has_value()
				&& view->board_seat->desktop == tiled->id() && view->board_seat->slice == slice,
			std::format("{} is seated in its slice of Desktop 2", title));
		check(view->frame_box() == slot,
			std::format("and fills it ({},{} {}x{})", view->frame_box().x, view->frame_box().y,
				view->frame_box().width, view->frame_box().height));
	}
	const Desktop *own = server->canvas.fullscreen_desktops.own_desktop(*fullscreen);
	check(server->canvas.desktops.size() == 3 && own != nullptr && own != first && own != tiled,
		std::format("the fullscreen window holds a desktop of its own, a third ({} desktops)",
			server->canvas.desktops.size()));
	if (own != nullptr) {
		check(!overlap(own->frame(), first->frame()) && !overlap(own->frame(), tiled->frame()),
			"which overlaps neither of the others");
		check(server->canvas.desktop_of(*fullscreen) == own
				&& fullscreen->mode == WindowMode::fullscreen
				&& fullscreen->content_box() == own->frame(),
			"and fills it fullscreen");
	}
	check(fullscreen->saved == fullscreen_box, "leaving fullscreen goes back to the saved box");
	check(server->views == std::vector<View *>{x11, left, placed, fullscreen, right},
		"the stacking order is the saved one");
	check(server->focus.focused_view() == x11, "the focus is on the window that had it");
	Camera camera = output().camera.destination();
	check(std::abs(camera.cx - screen_width / 2.0) < 1 && std::abs(camera.cy - screen_height / 2.0) < 1
			&& camera.zoom == 1,
		std::format("the screen still looks at Desktop 1 as saved ({:.0f},{:.0f} at {})",
			camera.cx, camera.cy, camera.zoom));
	run_msg("state", "", "state-windows");
	return after(300);
}

Result the_places_window_list() {
	if (auto wait = wait_for(command_done("state-windows"))) {
		return *wait;
	}
	check(command_code("state-windows") == 0, "`msg state` answered");
	std::vector<WindowRow> rows = window_rows(command_out("state-windows"));
	check(rows.size() == 5, std::format("the window list has five windows ({})", rows.size()));
	const WindowRow *x11 = row_titled(rows, x11_title);
	const WindowRow *placed = row_titled(rows, placed_title);
	const WindowRow *fullscreen = row_titled(rows, fullscreen_title);
	const WindowRow *left = row_titled(rows, left_title);
	const WindowRow *right = row_titled(rows, right_title);
	if (x11 == nullptr || placed == nullptr || fullscreen == nullptr || left == nullptr
			|| right == nullptr) {
		check(false, "each window is listed by its title");
		return finish();
	}
	check(x11->app_id == x11_app && x11->entry == x11_app,
		"the X11 window's app id is its class, named by the desktop entry of its app");
	check(placed->app_id == boxes_app && placed->entry == boxes_app && left->entry == boxes_app,
		"the others are of the boxes app");
	auto id_of_number = [](int number) -> std::optional<long long> {
		const Desktop *desktop = server->canvas.desktops.by_number(number);
		return desktop != nullptr ? std::optional<long long>{static_cast<int>(desktop->id())}
			: std::nullopt;
	};
	const Desktop *own = fullscreen != nullptr
		? server->canvas.fullscreen_desktops.own_desktop(*titled(fullscreen_title)) : nullptr;
	check(x11->desktop == id_of_number(1) && placed->desktop == id_of_number(1),
		"the X11 window and the first window are listed on Desktop 1");
	check(left->desktop == id_of_number(tiled_number) && right->desktop == id_of_number(tiled_number),
		"the seated windows are listed on Desktop 2");
	check(own != nullptr && fullscreen->desktop == std::optional<long long>{static_cast<int>(own->id())},
		"the fullscreen window is listed on its own desktop");
	check(x11->focused && !placed->focused && !fullscreen->focused && !left->focused
			&& !right->focused,
		"the focus is on the X11 window");
	return after(200);
}

Result the_screen_shows_desktop_one() {
	View *x11 = titled(x11_title);
	View *placed = titled(placed_title);
	if (x11 == nullptr || placed == nullptr) {
		return finish();
	}
	// The two windows left on Desktop 1 show their own colours; where the
	// fullscreen window stood there is nothing now, it is on its own desktop.
	Point in_x11 = on_screen(*x11, x11_box.width / 2.0, x11_box.height / 2.0);
	Point in_placed = on_screen(*placed, placed_box.width / 2.0, placed_box.height / 2.0);
	Point left_behind = output().canvas_to_local(fullscreen_box.x + fullscreen_box.width / 2.0,
		fullscreen_box.y + fullscreen_box.height / 2.0);
	// The picture is taken with the screen at rest on Desktop 1.
	if (auto wait = shot_until("places-desktop-1", [&](const Image &picture) {
			return is_colour(picture, in_x11, x11_rgb) && is_colour(picture, in_placed, client_rgb);
		})) {
		return *wait;
	}
	std::optional<Image> picture = read_shot("places-desktop-1");
	check(picture.has_value(), "the screenshot was taken");
	if (picture.has_value()) {
		check(is_colour(*picture, in_x11, x11_rgb), "the X11 window is on the screen at its box");
		check(is_colour(*picture, in_placed, client_rgb), "so is the first window of the boxes app");
		check(!is_colour(*picture, left_behind, client_rgb),
			"and the fullscreen window left Desktop 1");
	}
	output().goto_desktop(*server->canvas.desktops.by_number(tiled_number));
	return after(200);
}

Result the_screen_shows_desktop_two() {
	View *left = titled(left_title);
	View *right = titled(right_title);
	if (left == nullptr || right == nullptr) {
		return finish();
	}
	auto in = [](const View &view) {
		return on_screen(view, view.content_box().width / 2.0, view.content_box().height / 2.0);
	};
	auto both_up = [&](const Image &picture) {
		return is_client_colour(picture, in(*left)) && is_client_colour(picture, in(*right));
	};
	if (auto wait = shot_until("places-desktop-2", [&](const Image &picture) {
			return settled(output()) && both_up(picture);
		})) {
		return *wait;
	}
	std::optional<Image> picture = read_shot("places-desktop-2");
	check(picture.has_value() && both_up(*picture),
		"Desktop 2 shows its two windows side by side");
	return after(200);
}

// The restore is over: the state is kept current again, with every window it
// brought back, the seats and the stacking order, and without the desktop the
// fullscreen window made.
Result the_places_are_kept_again() {
	auto state = saved_state(config::session_file);
	if (auto wait = wait_for(state.has_value() && state->windows.size() == 5
			&& state->windows[0].title == x11_title, {.budget_ms = 20'000})) {
		return *wait;
	}
	check(state.has_value() && state->windows.size() == 5,
		"session.json lists the five windows again once the restore is over");
	if (!state.has_value() || state->windows.size() != 5) {
		return finish();
	}
	const std::vector<restore::SavedWindow> &windows = state->windows;
	check(windows[0].title == x11_title && windows[0].app_id == x11_app && windows[0].focused,
		"the X11 window on top, with the focus");
	check(windows[1].title == left_title
			&& windows[1].seat == restore::SavedSeat{tiled_number, left_half},
		"then the window seated on the left of Desktop 2");
	check(windows[2].title == placed_title && windows[2].box == placed_box && !windows[2].seat,
		"then the one at its box");
	check(windows[3].title == fullscreen_title && windows[3].mode == WindowMode::fullscreen
			&& windows[3].box == fullscreen_box,
		"then the fullscreen one with the box it restores to");
	check(windows[4].title == right_title
			&& windows[4].seat == restore::SavedSeat{tiled_number, right_half},
		"and the one on the right of Desktop 2");
	check(state->desktops.size() == 2 && state->desktops[0].number != state->desktops[1].number,
		"the desktop the fullscreen window holds is not saved: it makes it again");
	return finish();
}

// The toplevel titled `title`, mapped or not.
View *toplevel_titled(std::string_view title) {
	for (const std::unique_ptr<View> &view : server->toplevels) {
		if (view->shell_title() != nullptr && view->shell_title() == title) {
			return view.get();
		}
	}
	return nullptr;
}

// A window that took a place of the restore at its first commit and has no
// buffer yet.
bool claimed_and_unmapped(const View *view) {
	return view != nullptr && view->restored.has_value() && !view->mapped;
}

// The first window is up and the late one has claimed its place with its first
// commit: the restore waits for it, and gives no focus yet.
Result the_restore_waits_for_the_late_window() {
	if (auto wait = wait_for(titled(placed_title) != nullptr
			&& claimed_and_unmapped(toplevel_titled(late_title)), {.budget_ms = 30'000})) {
		return *wait;
	}
	check(titled(placed_title) != nullptr, "the first window is up");
	check(claimed_and_unmapped(toplevel_titled(late_title)),
		"the late window has claimed its place and has no buffer");
	check(mapped_windows() == 1 && server->focus.focused_view() == nullptr,
		"the restore waits for it: one window up, and no focus given yet");
	return after(100);
}

// The restore's wait lapses and the restore ends, with the late window still
// without a buffer: only its end gives the focus to the window that had it.
Result the_restore_ends_without_it() {
	View *placed = titled(placed_title);
	if (auto wait = wait_for(placed != nullptr && server->focus.focused_view() == placed,
			{.budget_ms = config::restore_wait_ms + 15'000})) {
		return *wait;
	}
	check(placed != nullptr && server->focus.focused_view() == placed,
		"the restore ended: the first window has the focus");
	check(claimed_and_unmapped(toplevel_titled(late_title)) && mapped_windows() == 1,
		"and the late window still has no buffer");
	check_one_desktop("when the restore ends");
	return after(100);
}

// The late window gets its buffer and maps, over a restore that has ended:
// it goes fullscreen on a desktop of its own, the screen staying on Desktop 1.
Result the_late_window_comes_back() {
	if (auto wait = wait_for(titled(late_title) != nullptr, {.budget_ms = 30'000})) {
		return *wait;
	}
	View *placed = titled(placed_title);
	View *late = titled(late_title);
	Desktop *first = server->canvas.desktops.by_number(1);
	check(placed != nullptr && late != nullptr && first != nullptr,
		"both windows and Desktop 1 are there");
	if (placed == nullptr || late == nullptr || first == nullptr) {
		return finish();
	}
	const Desktop *own = server->canvas.fullscreen_desktops.own_desktop(*late);
	check(server->canvas.desktops.size() == 2 && own != nullptr && own != first,
		std::format("the late window holds a desktop of its own, a second ({} desktops)",
			server->canvas.desktops.size()));
	if (own != nullptr) {
		check(!overlap(own->frame(), first->frame()), "which does not overlap Desktop 1");
		check(server->canvas.desktop_of(*late) == own && late->mode == WindowMode::fullscreen
				&& late->content_box() == own->frame(),
			"and the window fills it fullscreen");
	}
	check(late->saved == fullscreen_box, "leaving fullscreen goes back to the saved box");
	check(server->canvas.desktop_of(*placed) == first && placed->content_box() == placed_box,
		"the first window stays at its saved box on Desktop 1");
	check(server->focus.focused_view() == placed, "the focus stays on the window that had it");
	Camera camera = output().camera.destination();
	check(std::abs(camera.cx - screen_width / 2.0) < 1 && std::abs(camera.cy - screen_height / 2.0) < 1
			&& camera.zoom == 1,
		std::format("the screen still looks at Desktop 1 as saved ({:.0f},{:.0f} at {})",
			camera.cx, camera.cy, camera.zoom));
	run_msg("state", "", "state-windows");
	return after(300);
}

struct DesktopRow {
	long long id = 0, number = 0;
};

std::vector<DesktopRow> desktop_rows(std::string_view text) {
	std::vector<DesktopRow> rows;
	JsonAnswer answer(text);
	JsonObject *state = answer.object();
	JsonArray *desktops = state != nullptr ? json_object_get_array_member(state, "desktops")
		: nullptr;
	for (guint i = 0; desktops != nullptr && i < json_array_get_length(desktops); i++) {
		JsonObject *row = json_array_get_object_element(desktops, i);
		rows.push_back({.id = member_int(row, "id").value_or(0),
			.number = member_int(row, "number").value_or(0)});
	}
	return rows;
}

// The control socket's window list has no mode of its own: the late window
// is fullscreen where it is listed on a desktop that is not one of the saved
// ones, which the state's desktops list as a second.
Result the_late_window_list() {
	if (auto wait = wait_for(command_done("state-windows"))) {
		return *wait;
	}
	check(command_code("state-windows") == 0, "`msg state` answered");
	const std::string text = command_out("state-windows");
	std::vector<WindowRow> rows = window_rows(text);
	std::vector<DesktopRow> desktops = desktop_rows(text);
	check(rows.size() == 2, std::format("the window list has two windows ({})", rows.size()));
	const WindowRow *placed = row_titled(rows, placed_title);
	const WindowRow *late = row_titled(rows, late_title);
	if (placed == nullptr || late == nullptr) {
		check(false, "each window is listed by its title");
		return finish();
	}
	check(late->app_id == late_app && late->entry == late_app
			&& placed->app_id == boxes_app && placed->entry == boxes_app,
		"each is of the app it was saved for, named by its desktop entry");
	check(placed->focused && !late->focused, "the focus is on the first window");
	auto first = std::ranges::find(desktops, 1LL, &DesktopRow::number);
	auto own = std::ranges::find(desktops, late->desktop.value_or(-1), &DesktopRow::id);
	check(desktops.size() == 2 && first != desktops.end() && own != desktops.end()
			&& own->number != 1,
		std::format("the state lists Desktop 1 and a second desktop ({} desktops)",
			desktops.size()));
	check(first != desktops.end() && placed->desktop == std::optional<long long>{first->id},
		"the first window is listed on Desktop 1");
	check(own != desktops.end() && late->desktop != placed->desktop,
		"the late window is listed on the second one, its own");
	return after(200);
}

Result the_screen_shows_desktop_one_without_it() {
	View *placed = titled(placed_title);
	if (placed == nullptr) {
		return finish();
	}
	Point in_placed = on_screen(*placed, placed_box.width / 2.0, placed_box.height / 2.0);
	// Where the fullscreen window would cover Desktop 1 had it stayed there.
	Point left_behind = output().canvas_to_local(fullscreen_box.x + fullscreen_box.width / 2.0,
		fullscreen_box.y + fullscreen_box.height / 2.0);
	if (auto wait = shot_until("late-desktop-1", [&](const Image &picture) {
			return is_client_colour(picture, in_placed)
				&& !is_colour(picture, left_behind, late_rgb);
		})) {
		return *wait;
	}
	std::optional<Image> picture = read_shot("late-desktop-1");
	check(picture.has_value(), "the screenshot was taken");
	if (picture.has_value()) {
		check(is_client_colour(*picture, in_placed), "the first window is on the screen at its box");
		check(!is_colour(*picture, left_behind, late_rgb),
			"and the late window is not over Desktop 1: it is on its own desktop");
	}
	View *late = titled(late_title);
	Desktop *own = late != nullptr ? server->canvas.fullscreen_desktops.own_desktop(*late) : nullptr;
	if (own == nullptr) {
		return finish();
	}
	output().goto_desktop(*own);
	return after(200);
}

bool fills_with_late_colour(const Image &picture) {
	return picture.share_of(0xff000000 | late_rgb) > 0.99;
}

Result the_late_window_fills_the_screen() {
	if (auto wait = shot_until("late-fullscreen", [](const Image &picture) {
			return settled(output()) && fills_with_late_colour(picture);
		})) {
		return *wait;
	}
	std::optional<Image> picture = read_shot("late-fullscreen");
	check(picture.has_value() && fills_with_late_colour(*picture),
		"on its own desktop the late window fills the screen");
	return finish();
}

} // namespace

int main(int argc, char **argv) {
	if (argc > 1 && std::strcmp(argv[1], "saved") == 0) {
		choice = Choice::saved;
	} else if (argc > 1 && std::strcmp(argv[1], "off") == 0) {
		choice = Choice::off;
	} else if (argc > 1 && std::strcmp(argv[1], "places") == 0) {
		choice = Choice::places;
	} else if (argc > 1 && std::strcmp(argv[1], "late") == 0) {
		choice = Choice::late;
	} else if (argc > 1 && std::strcmp(argv[1], "timer") == 0) {
		choice = Choice::timer;
		refuse_restore_timer = true;
	}
	const char *name = choice == Choice::saved ? "restorewindows-saved"
		: choice == Choice::off ? "restorewindows-off"
		: choice == Choice::places ? "restorewindows-places"
		: choice == Choice::late ? "restorewindows-late"
		: choice == Choice::timer ? "restorewindows-timer" : "restorewindows";
	bool ready = choice == Choice::places
		? begin(name, {"CANVAS_WINDOWS_CLIENT", "CANVAS_X11_CLIENT"})
		: begin(name, {"CANVAS_WINDOWS_CLIENT"});
	if (!ready) {
		return 2;
	}
	// Before the server starts: it reads the entries, the files and the
	// choice at start-up. The desktop name is one a login manager may have
	// left; the session's own replaces it.
	setenv("XDG_CURRENT_DESKTOP", "left-by-the-login-manager", 1);
	scratch_env("XDG_DATA_HOME", "xdg-data");
	write_files();
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	options.own_session_files = true;
	std::vector<Step> steps;
	if (choice == Choice::off) {
		steps.push_back({"nothing has come back yet", nothing_has_come_back_yet});
		steps.push_back({"nothing comes back", nothing_comes_back});
	} else if (choice == Choice::places) {
		steps.push_back({"the places come back", the_places_come_back});
		steps.push_back({"the places window list", the_places_window_list});
		steps.push_back({"the screen shows desktop one", the_screen_shows_desktop_one});
		steps.push_back({"the screen shows desktop two", the_screen_shows_desktop_two});
		steps.push_back({"the places are kept again", the_places_are_kept_again});
	} else if (choice == Choice::timer) {
		steps.push_back({"the restore ends at once", the_restore_ends_at_once});
	} else if (choice == Choice::late) {
		steps.push_back({"the restore waits for the late window",
			the_restore_waits_for_the_late_window});
		steps.push_back({"the restore ends without it", the_restore_ends_without_it});
		steps.push_back({"the late window comes back", the_late_window_comes_back});
		steps.push_back({"the late window list", the_late_window_list});
		steps.push_back({"the screen shows desktop one without it",
			the_screen_shows_desktop_one_without_it});
		steps.push_back({"the late window fills the screen", the_late_window_fills_the_screen});
	} else {
		steps.push_back({"the windows come back", the_windows_come_back});
		steps.push_back({"the window list shows them", the_window_list_shows_them});
		steps.push_back({"the screen shows them", the_screen_shows_them});
		steps.push_back({"the state is kept again", the_state_is_kept_again});
	}
	return run(options, std::move(steps));
}
