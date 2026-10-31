// End-to-end scenario for the remote session's Wayland library
// (src/remote/wayland/), through tests/clients/remote-window-client.cpp in the
// real compositor on an output of scale 2. A remote_drawn window with a known
// picture: drawn one to one, one rectangle of it repainted and nothing else
// changed, no title bar. Its pointer, buttons, wheel, touchpad scrolling and
// keys as the client reports them, its cursor image as the compositor was
// asked for it, and a popup opened on a press: placed where it was asked,
// drawn, taking the pointer, ended by a press elsewhere: a press on another
// client's window, on a title bar or the empty canvas, a tap, the session
// locking and an exclusive layer surface mapping. The selection both
// ways between three instances. A screen window: the compositor's title bar,
// and fullscreen the picture scaled keeping its shape between black bars.
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "clients/remote-pattern.h"
#include "core/server.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/image.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/popup.h"
#include "windows/view.h"

using namespace harness;

namespace {

constexpr int output_scale = 2;

// The remote_drawn window's picture, in pixels at the output's scale, and what
// the client repaints of it on SIGUSR1.
constexpr int picture_w = 480, picture_h = 240;
constexpr wlr_box repainted_box = {100, 60, 120, 40};
// The popup it opens, in logical pixels in the window, and the picture that
// is drawn at the output's scale.
constexpr wlr_box popup_box = {40, 30, 60, 40};
constexpr int popup_picture_w = popup_box.width * output_scale;
constexpr int popup_picture_h = popup_box.height * output_scale;
// The screen window's picture, at scale 1.
constexpr int screen_w = 320, screen_h = 200;

Child client; // the remote_drawn window, which owns the selection first
Child reader; // takes the selection of the first
Child writer; // owns it after
Child screen; // the screen window
std::size_t mark = 0; // what `client` had said when the step under way acted
std::size_t reader_mark = 0; // the same for `reader`
std::size_t screen_mark = 0; // and for `screen`
Child locker; // the session locker
Child dialog; // an exclusive layer surface, as the password dialog is
int keys_before_lock_typing = 0; // the keys the locker had seen before the password was typed

// What the compositor was last asked to show as the pointer over the client.
struct CursorRequest {
	int count = 0;
	bool has_surface = false;
	int hot_x = 0, hot_y = 0;
	int width = 0, height = 0, scale = 0;
} cursor_request;

wl_listener cursor_listener = {.link = {}, .notify = [](wl_listener *, void *data) {
	auto *event = static_cast<wlr_seat_pointer_request_set_cursor_event *>(data);
	cursor_request.count++;
	cursor_request.has_surface = event->surface != nullptr;
	cursor_request.hot_x = event->hotspot_x;
	cursor_request.hot_y = event->hotspot_y;
	if (event->surface == nullptr) {
		return;
	}
	cursor_request.width = event->surface->current.width;
	cursor_request.height = event->surface->current.height;
	cursor_request.scale = event->surface->current.scale;
}};

// Commits `scale` on the output, the way a monitor's scale is changed, and
// puts its camera where the canvas lines up with the layout again.
void set_scale(Output &out, float scale) {
	wlr_output_state state;
	wlr_output_state_init(&state);
	wlr_output_state_set_scale(&state, scale);
	wlr_output_commit_state(out.wlr, &state);
	wlr_output_state_finish(&state);
	out.camera.jump(Camera{.cx = out.lx + out.width / 2.0, .cy = out.ly + out.height / 2.0,
		.zoom = 1});
}

// The lines `child` has said, whole, after offset `from`, the last that starts with `prefix`.
std::optional<std::string> last_line(Child &child, std::string_view prefix, std::size_t from = 0) {
	std::string_view said = child.said();
	said = said.substr(std::min(from, said.size()));
	std::optional<std::string> found;
	for (std::size_t end = said.find('\n'); end != std::string_view::npos; end = said.find('\n')) {
		std::string_view line = said.substr(0, end);
		if (line.starts_with(prefix)) {
			found = std::string(line);
		}
		said.remove_prefix(end + 1);
	}
	return found;
}

// The two numbers after `word` on the last such line.
std::optional<Point> point_said(Child &child, std::string_view word, std::size_t from = 0) {
	std::optional<std::string> line = last_line(child, word, from);
	if (!line) {
		return std::nullopt;
	}
	double x = 0, y = 0;
	if (std::sscanf(line->c_str() + word.size(), "%lf %lf", &x, &y) != 2) {
		return std::nullopt;
	}
	return Point{x, y};
}

// The sum of the steps of every `SCROLL <axis> <steps>` line said after `from`.
int steps_said(Child &child, std::string_view axis, std::size_t from) {
	std::string_view said = child.said();
	said = said.substr(std::min(from, said.size()));
	std::string word = std::format("SCROLL {} ", axis);
	int total = 0;
	for (std::size_t end = said.find('\n'); end != std::string_view::npos; end = said.find('\n')) {
		std::string line(said.substr(0, end));
		if (line.starts_with(word)) {
			total += std::atoi(line.c_str() + word.size());
		}
		said.remove_prefix(end + 1);
	}
	return total;
}

// The physical pixel of the output-local logical point `at`.
wlr_box pixel_of(Point at, int width, int height) {
	return {static_cast<int>(std::lround(at.x * output_scale)),
		static_cast<int>(std::lround(at.y * output_scale)), width, height};
}

// Where the view's surface starts, in the screen shot's pixels.
wlr_box surface_pixels(const View &view, int width, int height) {
	return pixel_of(on_screen(view, 0, 0), width, height);
}

uint32_t rgb(const Image &screen, int x, int y) {
	return screen.pixel(x, y) & 0xffffff;
}

// How many pixels of the picture at `where` the screen does not show as the
// pattern draws them: the picture's own pixels, drawn one to one. `margin`
// leaves out its edge.
long off_pattern(const Image &screen, const wlr_box &where, int margin) {
	long off = 0;
	for (int y = margin; y < where.height - margin; y++) {
		for (int x = margin; x < where.width - margin; x++) {
			if (rgb(screen, where.x + x, where.y + y)
					!= remote_pattern(x, y, where.width, where.height)) {
				off++;
			}
		}
	}
	return off;
}

// How many pixels of `box` are not `colour`.
long not_colour(const Image &screen, const wlr_box &box, uint32_t colour) {
	long off = 0;
	for (int y = box.y; y < box.y + box.height; y++) {
		for (int x = box.x; x < box.x + box.width; x++) {
			if (rgb(screen, x, y) != colour) {
				off++;
			}
		}
	}
	return off;
}

View *remote_drawn_view() {
	return titled("remote-drawn");
}

Result devices() {
	attach_pointer();
	attach_keyboard();
	return after(300);
}

Result output_scale_two() {
	set_scale(output(), output_scale);
	check(output().wlr->scale == output_scale, "the output is of scale 2");
	return after(400);
}

Result window_starts() {
	wl_signal_add(&server->seat->events.request_set_cursor, &cursor_listener);
	check(client.start_client("CANVAS_REMOTE_WINDOW_CLIENT",
			{"--role", "remote_drawn", "--size", std::format("{},{}", picture_w, picture_h),
				"--scale", "2", "--title", "remote-drawn", "--damage",
				std::format("{},{},{},{}", repainted_box.x, repainted_box.y, repainted_box.width,
					repainted_box.height),
				"--popup",
				std::format("{},{},{},{}", popup_box.x, popup_box.y, popup_box.width,
					popup_box.height),
				"--cursor", "24,4,6,2", "--own", "text from the first", "--print-selection"}),
		"the remote window client started");
	return after(500);
}

Result window_maps() {
	if (auto wait = wait_for(remote_drawn_view() != nullptr && client.said_line("SELECTION OWNED")
			&& settled())) {
		return *wait;
	}
	check(remote_drawn_view() != nullptr, "the remote_drawn window mapped");
	return after(200);
}

// A scale-2 picture on a scale-2 output is the screen's own pixels.
Result drawn_one_to_one() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		check(false, "the window is there to be shot");
		return finish();
	}
	wlr_box where = surface_pixels(*view, picture_w, picture_h);
	if (auto wait = shot_until("drawn", [&](const Image &screen) {
			return off_pattern(screen, where, 4) == 0;
		})) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("drawn");
	check(screen.has_value(), "the screen was shot");
	if (!screen) {
		return finish();
	}
	long off = off_pattern(*screen, where, 4);
	check(off == 0, std::format("the picture is drawn one to one: {} of its pixels differ", off));
	return after(200);
}

Result remote_drawn_has_no_title_bar() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	check(!view->deco.ssd, "the remote_drawn window negotiated no server-side decoration");
	check(view->frame_box().height == view->content_box().height
			&& view->frame_box().width == view->content_box().width,
		"and its frame is its picture");
	wlr_box above = surface_pixels(*view, picture_w, 0);
	std::optional<Image> screen = read_shot("drawn");
	if (!screen) {
		return finish();
	}
	// Whatever is above the window is the canvas, as it is further above.
	uint32_t canvas = rgb(*screen, above.x + 200, above.y - 80);
	check(rgb(*screen, above.x + 200, above.y - 4) == canvas
			&& rgb(*screen, above.x + 200, above.y - 24) == canvas,
		"no title bar is drawn above it");
	return after(200);
}

Result picture_repainted() {
	mark = client.said().size();
	client.signal(SIGUSR1);
	return after(300);
}

// One rectangle changes, the rest of the screen does not.
Result only_the_rectangle_changed() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	wlr_box where = surface_pixels(*view, picture_w, picture_h);
	wlr_box changed = {where.x + repainted_box.x, where.y + repainted_box.y, repainted_box.width,
		repainted_box.height};
	if (auto wait = wait_for(client.said_line("REPAINTED", mark))) {
		return *wait;
	}
	if (auto wait = shot_until("repainted", [&](const Image &screen) {
			return not_colour(screen, changed, remote_damage_colour) == 0;
		})) {
		return *wait;
	}
	std::optional<Image> before = read_shot("drawn"), after_it = read_shot("repainted");
	check(before.has_value() && after_it.has_value(), "both shots were read");
	if (!before || !after_it) {
		return finish();
	}
	long off = not_colour(*after_it, changed, remote_damage_colour);
	check(off == 0, std::format("the repainted rectangle shows its new colour ({} pixels off)", off));
	std::span<const wlr_box> inside(&changed, 1);
	long outside = after_it->differing(*before, {.skip = inside});
	check(outside == 0, std::format("nothing else on the screen changed ({} pixels differ)", outside));
	check(after_it->differing(*before, {.within = changed}) == static_cast<long>(changed.width) * changed.height,
		"and every pixel of the rectangle did");
	return after(200);
}

Result pointer_enters() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, 100, 50);
	move_to(at.x, at.y);
	return after(300);
}

Result pointer_entered() {
	if (auto wait = wait_for(point_said(client, "ENTER ", mark).has_value())) {
		return *wait;
	}
	std::optional<Point> enter = point_said(client, "ENTER ", mark);
	check(enter.has_value(), "the pointer entered the window");
	if (enter) {
		check_near(enter->x, 100, 0.5, "at its surface x");
		check_near(enter->y, 50, 0.5, "and its surface y");
	}
	return after(200);
}

Result cursor_asked_for() {
	if (auto wait = wait_for(cursor_request.count > 0)) {
		return *wait;
	}
	check(cursor_request.has_surface, "the compositor was asked for the client's cursor image");
	// 24 pixels at scale 2, hotspot 4,6: 12 logical px, hotspot 2,3
	check(cursor_request.scale == 2 && cursor_request.width == 12 && cursor_request.height == 12,
		std::format("a 24 px image of scale 2 ({}x{} at scale {})", cursor_request.width,
			cursor_request.height, cursor_request.scale));
	check(cursor_request.hot_x == 2 && cursor_request.hot_y == 3,
		std::format("with its hotspot at 2,3 ({},{})", cursor_request.hot_x, cursor_request.hot_y));
	return after(100);
}

Result pointer_moves() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, 120, 70);
	move_to(at.x, at.y);
	return after(300);
}

Result pointer_moved() {
	if (auto wait = wait_for(point_said(client, "MOTION ", mark).has_value())) {
		return *wait;
	}
	std::optional<Point> motion = point_said(client, "MOTION ", mark);
	if (motion) {
		check_near(motion->x, 120, 0.5, "motion arrives at its surface x");
		check_near(motion->y, 70, 0.5, "and its surface y");
	}
	return after(100);
}

Result button_pressed() {
	mark = client.said().size();
	button(BTN_RIGHT, true);
	button(BTN_RIGHT, false);
	return after(300);
}

Result button_arrived() {
	if (auto wait = wait_for(last_line(client, "BUTTON 273 0 ", mark).has_value())) {
		return *wait;
	}
	check(last_line(client, "BUTTON 273 1 ", mark).has_value(), "a press arrives with its linux code");
	check(last_line(client, "BUTTON 273 0 ", mark).has_value(), "and its release");
	check(!last_line(client, "POPUP ").has_value(), "a right press opens no popup");
	return after(100);
}

Result wheel_turned() {
	mark = client.said().size();
	wheel(120);
	wheel(-240);
	wheel(120);
	wheel(360);
	return after(300);
}

Result wheel_arrived() {
	if (auto wait = wait_for(client.count("SCROLL vertical") >= 4)) {
		return *wait;
	}
	check(steps_said(client, "vertical", mark) == 3, std::format(
		"wheel notches arrive as steps, 1 - 2 + 1 + 3 = 3 ({})", client.since(mark)));
	check(last_line(client, "SCROLL vertical 3", mark).has_value(),
		"and three notches at once as three steps");
	return after(100);
}

// Fingers on a touchpad travel in logical pixels; a step is 15 of them.
Result touchpad_scrolled() {
	mark = client.said().size();
	touchpad_scroll(10);
	touchpad_scroll(10);
	touchpad_scroll(10);
	return after(300);
}

Result touchpad_arrived() {
	if (auto wait = wait_for(steps_said(client, "vertical", mark) >= 2)) {
		return *wait;
	}
	check(steps_said(client, "vertical", mark) == 2,
		std::format("30 px of finger travel arrive as two steps ({})", client.since(mark)));
	return after(100);
}

Result keys_typed() {
	mark = client.said().size();
	tap(KEY_A);
	chord(KEY_A, mods::shift);
	chord(KEY_C, mods::ctrl);
	return after(300);
}

Result keys_arrived() {
	if (auto wait = wait_for(client.said_line("KEY 46 0x63 0 ctrl", mark))) {
		return *wait;
	}
	check(client.said_line("KEY 30 0x61 1 none", mark) && client.said_line("KEY 30 0x61 0 none", mark),
		std::format("a key arrives as its keysym, a ({})", client.since(mark)));
	check(client.said_line("KEY 30 0x41 1 shift", mark) && client.said_line("KEY 30 0x41 0 shift", mark),
		"with shift held it is the keysym A, and the modifier named");
	check(client.said_line("KEY 42 0xffe1 1 none", mark),
		"a modifier key is its own keysym, and its own effect follows it");
	check(client.said_line("KEY 29 0xffe3 1 none", mark) && client.said_line("KEY 46 0x63 1 ctrl", mark),
		"control held names itself on the key after it");
	check(client.said_line("STATE 30 38 0x41 shift", mark) && client.said_line("STATE 46 54 0x63 ctrl", mark),
		std::format("the keyboard's xkb state comes with the key, modifiers as they were when it arrived ({})",
			client.since(mark)));
	check(client.said_line("STATE 42 50 0xffe1 none", mark),
		"a modifier key's own effect is not yet in that state");
	return after(100);
}

Result popup_press() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, 200, 100);
	click(at.x, at.y);
	return after(400);
}

Result popup_opened() {
	std::string placed = std::format("POPUP CONFIGURE {} {} {} {}", popup_box.x, popup_box.y,
		popup_box.width, popup_box.height);
	if (auto wait = wait_for(client.said_line(placed, mark) && server->popups.size() == 1)) {
		return *wait;
	}
	check(client.said_line(placed, mark),
		std::format("the popup was placed at its point, in the window's coordinates ({})",
			client.since(mark)));
	check(server->popups.size() == 1, "the compositor holds the popup");
	check(!client.said_line("POPUP DONE", mark), "and it was not dismissed: its grab is the press's");
	return after(200);
}

Result popup_drawn() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	wlr_box window = surface_pixels(*view, picture_w, picture_h);
	wlr_box where = {window.x + popup_box.x * output_scale, window.y + popup_box.y * output_scale,
		popup_picture_w, popup_picture_h};
	if (auto wait = shot_until("popup", [&](const Image &screen) {
			return off_pattern(screen, where, 2) == 0;
		})) {
		return *wait;
	}
	std::optional<Image> screen = read_shot("popup");
	if (!screen) {
		check(false, "the screen was shot");
		return finish();
	}
	long off = off_pattern(*screen, where, 2);
	check(off == 0, std::format("the popup's picture is drawn one to one over the window ({} off)", off));
	return after(200);
}

Result pointer_into_popup() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, popup_box.x + 20, popup_box.y + 20);
	move_to(at.x, at.y);
	return after(300);
}

Result popup_took_pointer() {
	if (auto wait = wait_for(point_said(client, "POPUP ENTER ", mark).has_value())) {
		return *wait;
	}
	std::optional<Point> enter = point_said(client, "POPUP ENTER ", mark);
	if (enter) {
		check_near(enter->x, 20, 0.5, "the pointer entered the popup at its own x");
		check_near(enter->y, 20, 0.5, "and its own y");
	}
	check(client.said_line("LEAVE", mark), "and left the window");
	mark = client.said().size();
	View *view = remote_drawn_view();
	Point at = on_screen(*view, popup_box.x + 25, popup_box.y + 15);
	move_to(at.x, at.y);
	button(BTN_LEFT, true);
	button(BTN_LEFT, false);
	return after(300);
}

Result popup_input() {
	if (auto wait = wait_for(last_line(client, "POPUP BUTTON 272 0 ", mark).has_value())) {
		return *wait;
	}
	std::optional<Point> motion = point_said(client, "POPUP MOTION ", mark);
	check(motion.has_value(), "motion goes to the popup");
	if (motion) {
		check_near(motion->x, 25, 0.5, "in the popup's own x");
		check_near(motion->y, 15, 0.5, "and y");
	}
	check(last_line(client, "POPUP BUTTON 272 1 ", mark).has_value(), "and its press");
	check(!client.said_line("POPUP DONE", mark), "the popup is still open");
	return after(100);
}

// A second client's window comes up while the popup holds the grab.
Result reader_starts() {
	check(server->seat->selection_source != nullptr, "the first window owns the selection");
	check(reader.start_client("CANVAS_REMOTE_WINDOW_CLIENT",
			{"--title", "reader", "--size", "160,100", "--print-selection"}),
		"a second client started");
	return after(500);
}

Result reader_maps() {
	if (auto wait = wait_for(titled("reader") != nullptr && settled())) {
		return *wait;
	}
	check(titled("reader") != nullptr, "the second client's window mapped");
	return after(200);
}

// The first window has the focus and the second client's stands clear of it,
// so that a press on the second one is what moves the focus there.
Result reader_beside_first() {
	View *first = remote_drawn_view(), *second = titled("reader");
	if (first == nullptr || second == nullptr) {
		check(false, "both windows are there");
		return finish();
	}
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	wlr_box beside = frame_on_screen(*first);
	second->translate(beside.x + beside.width + 20 - frame_on_screen(*second).x, 0);
	server->focus.focus_view(first);
	check(server->focus.focused_view() == first && server->views.front() == first,
		"the first window is focused and in front, with its popup open");
	return after(300);
}

// A press on another client's window ends the popup's grab: its surface is
// not the grab client's, so the press reaches no one.
Result press_on_other_client() {
	View *view = titled("reader");
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, 80, 50);
	click(at.x, at.y);
	return after(400);
}

Result popup_dismissed() {
	if (auto wait = wait_for(client.said_line("POPUP DONE", mark) && server->popups.empty())) {
		return *wait;
	}
	check(client.said_line("POPUP DONE", mark), "a press on another client's window dismisses the popup");
	check(server->popups.empty(), "and the compositor holds none");
	return after(100);
}

// The press that dismissed the popup is a press on a window like any other:
// it raises the window and gives it the keyboard, and it is no click on it.
Result press_focused_the_window() {
	View *view = titled("reader");
	if (view == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(reader.said_line("KEYBOARD ENTER"))) {
		return *wait;
	}
	check(server->focus.focused_view() == view && server->views.front() == view,
		"the press focused and raised the window it landed on");
	check(server->seat->keyboard_state.focused_surface == view->surface(),
		"and the keyboard is with that window, as soon as the popup's grab ended");
	check(!last_line(reader, "BUTTON ").has_value(), "the press that dismissed the popup is not a click on it");
	return after(100);
}

Result reader_told() {
	if (auto wait = wait_for(reader.said_line("SELECTION TEXT text from the first"))) {
		return *wait;
	}
	check(reader.said_line("SELECTION OFFER 1"), "the second client was told of a text selection");
	check(reader.said_line("SELECTION TEXT text from the first"),
		std::format("and read the first one's text ({})", reader.since(0)));
	return after(100);
}

Result writer_starts() {
	check(writer.start_client("CANVAS_REMOTE_WINDOW_CLIENT",
			{"--title", "writer", "--size", "160,100", "--own", "text from the third"}),
		"a third client started");
	return after(500);
}

Result writer_owns() {
	if (auto wait = wait_for(writer.said_line("SELECTION OWNED") && client.said_line("SELECTION LOST"))) {
		return *wait;
	}
	check(writer.said_line("SELECTION OWNED"), "the third client owns the selection");
	check(client.said_line("SELECTION LOST"), "and the first was told another client took it");
	return after(200);
}

// Focus goes back to the first window, which is told what the third one owns.
Result first_window_focused() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, 10, 10); // its corner, which the other windows do not cover
	click(at.x, at.y, BTN_RIGHT);
	return after(400);
}

Result first_window_told() {
	if (auto wait = wait_for(client.said_line("SELECTION TEXT text from the third", mark))) {
		return *wait;
	}
	check(client.said_line("SELECTION TEXT text from the third", mark),
		std::format("the first window read the text another client owns ({})", client.since(mark)));
	return after(100);
}

// The popup opens again, and the keyboard is moved to another window while it
// holds its grab: the popup's client keeps the keyboard until the popup goes.
Result popup_again() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return finish();
	}
	mark = client.said().size();
	Point at = on_screen(*view, 10, 10);
	click(at.x, at.y);
	return after(400);
}

Result keyboard_moved_under_the_grab() {
	std::string placed = std::format("POPUP CONFIGURE {} {} {} {}", popup_box.x, popup_box.y,
		popup_box.width, popup_box.height);
	if (auto wait = wait_for(client.said_line(placed, mark) && server->popups.size() == 1)) {
		return *wait;
	}
	View *first = remote_drawn_view(), *second = titled("reader");
	if (first == nullptr || second == nullptr) {
		check(false, "both windows are there");
		return finish();
	}
	reader_mark = reader.said().size();
	server->focus.focus_view(second);
	check(server->focus.focused_view() == second, "the second client's window has the focus");
	check(server->seat->keyboard_state.focused_surface == first->surface(),
		"while the popup holds its grab the keyboard stays with its client");
	mark = client.said().size();
	client.signal(SIGHUP);
	return after(400);
}

// The popup's client closes it: the keyboard goes where the compositor last put it.
Result popup_closed_by_its_client() {
	View *second = titled("reader");
	if (second == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(client.said_line("POPUP CLOSED", mark) && server->popups.empty()
			&& reader.said_line("KEYBOARD ENTER", reader_mark))) {
		return *wait;
	}
	check(client.said_line("POPUP CLOSED", mark), "the popup's client closed it");
	check(server->seat->keyboard_state.focused_surface == second->surface(),
		"and the keyboard went to the window the compositor had focused");
	check(reader.said_line("KEYBOARD ENTER", reader_mark), "which was told it has the keyboard");
	return after(100);
}

// The popup opens on the first window, whose corner nothing covers, and its
// client has the keyboard: the first window is clicked into the focus.
void open_popup_on_first_window() {
	View *view = remote_drawn_view();
	if (view == nullptr) {
		return;
	}
	mark = client.said().size();
	Point at = on_screen(*view, 10, 10);
	click(at.x, at.y);
}

bool popup_is_open() {
	std::string placed = std::format("POPUP CONFIGURE {} {} {} {}", popup_box.x, popup_box.y,
		popup_box.width, popup_box.height);
	return client.said_line(placed, mark) && server->popups.size() == 1;
}

Result popup_before_lock() {
	open_popup_on_first_window();
	return after(400);
}

// The session locks while the popup holds its grab.
Result session_locks() {
	if (auto wait = wait_for(popup_is_open())) {
		return *wait;
	}
	check(popup_is_open(), "the popup is open");
	check(!client.said_line("POPUP DONE", mark), "and holds its grab");
	check(locker.start_client("CANVAS_LOCK_CLIENT"), "the locker started");
	return after(600);
}

// The password typed on the lock screen is the locker's: the popup's client is
// told it is done and keeps nothing of the keyboard.
Result lock_ended_the_grab() {
	if (auto wait = wait_for(locker.count("DRAWN") > 0 && client.said_line("POPUP DONE", mark)
			&& server->popups.empty())) {
		return *wait;
	}
	check(server->lock.locked(), "the session is locked");
	check(client.said_line("POPUP DONE", mark), "the popup was told it is done when the session locked");
	check(server->popups.empty(), "and the compositor holds none");
	check(server->seat->keyboard_state.focused_surface == server->lock.surface_for(output()),
		"the keyboard is with the locker");
	mark = client.said().size();
	keys_before_lock_typing = locker.count("KEY");
	type_text("pw");
	click(300, 200);
	return after(400);
}

Result password_reached_the_locker() {
	if (auto wait = wait_for(locker.count("KEY") >= keys_before_lock_typing + 2
			&& locker.count("BUTTON") >= 1)) {
		return *wait;
	}
	check(locker.count("KEY") >= keys_before_lock_typing + 2,
		std::format("the keys typed on the lock screen reached the locker ({} seen)", locker.count("KEY")));
	check(!last_line(client, "KEY ", mark).has_value(),
		std::format("and none reached the popup's client ({})", client.since(mark)));
	check(locker.count("BUTTON") >= 1, "a click on the lock screen reached the locker");
	locker.signal(SIGUSR1);
	return after(400);
}

Result session_unlocks() {
	if (auto wait = wait_for(!server->lock.locked())) {
		return *wait;
	}
	check(!server->lock.locked(), "the locker unlocked the session");
	locker.stop();
	return after(300);
}

Result popup_before_dialog() {
	open_popup_on_first_window();
	return after(400);
}

// A layer surface that holds the keyboard exclusively (the password dialog) maps
// while the popup holds its grab.
Result dialog_maps() {
	if (auto wait = wait_for(popup_is_open())) {
		return *wait;
	}
	check(popup_is_open(), "the popup is open");
	check(dialog.start_client("CANVAS_SEAT_CLIENT", {"--layer=dialog", "--size=200x100"}),
		"an exclusive layer surface started");
	return after(600);
}

Result dialog_ended_the_grab() {
	if (auto wait = wait_for(dialog.said_line("KEYBOARD ENTER") && client.said_line("POPUP DONE", mark)
			&& server->popups.empty())) {
		return *wait;
	}
	check(client.said_line("POPUP DONE", mark), "the popup was told it is done when the dialog mapped");
	check(server->popups.empty(), "and the compositor holds none");
	check(dialog.said_line("KEYBOARD ENTER"), "the dialog has the keyboard");
	mark = client.said().size();
	tap(KEY_B);
	return after(400);
}

Result dialog_got_the_key() {
	if (auto wait = wait_for(dialog.said_line("KEY 48 pressed"))) {
		return *wait;
	}
	check(dialog.said_line("KEY 48 pressed"), "a key typed with the dialog open reaches the dialog");
	check(!last_line(client, "KEY ", mark).has_value(),
		std::format("and not the popup's client ({})", client.since(mark)));
	dialog.stop();
	return after(400);
}

Result screen_window_starts() {
	reader.stop();
	writer.stop();
	check(screen.start_client("CANVAS_REMOTE_WINDOW_CLIENT",
			{"--role", "screen", "--title", "remote-screen", "--size",
				std::format("{},{}", screen_w, screen_h), "--scale", "1", "--background", "808080"}),
		"a screen window started");
	return after(500);
}

Result screen_window_maps() {
	if (auto wait = wait_for(titled("remote-screen") != nullptr && settled())) {
		return *wait;
	}
	return after(200);
}

Result screen_window_has_a_title_bar() {
	View *view = titled("remote-screen");
	check(view != nullptr, "the screen window mapped");
	if (view == nullptr) {
		return finish();
	}
	check(view->deco.ssd, "the screen window has the compositor's title bar");
	check(view->frame_box().height > view->content_box().height,
		"which makes its frame taller than its picture");
	return after(100);
}

// A press the compositor keeps ends a popup's grab as a press on another
// client's window does. The windows stand apart: the first window's corner,
// the screen window's title bar and a point of the canvas are all clear.
constexpr Point empty_canvas = {30, 300};

Result windows_apart() {
	View *first = remote_drawn_view(), *second = titled("remote-screen");
	if (first == nullptr || second == nullptr) {
		check(false, "both windows are there");
		return finish();
	}
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	wlr_box where = frame_on_screen(*first);
	first->translate(10 - where.x, 10 - where.y);
	second->translate(10 + where.width + 10 - frame_on_screen(*second).x,
		10 - frame_on_screen(*second).y);
	for (View *view : {first, second}) {
		wlr_box frame = frame_on_screen(*view);
		check(!wlr_box_contains_point(&frame, empty_canvas.x, empty_canvas.y),
			"a point of the canvas lies clear of both windows");
	}
	return after(300);
}

Result popup_before_title_bar() {
	open_popup_on_first_window();
	return after(400);
}

Result title_bar_pressed() {
	if (auto wait = wait_for(popup_is_open())) {
		return *wait;
	}
	View *second = titled("remote-screen");
	if (second == nullptr) {
		return finish();
	}
	check(popup_is_open(), "the popup is open");
	screen_mark = screen.said().size();
	Point at = title_point(*second);
	click(at.x, at.y);
	return after(400);
}

Result title_bar_press_ended_the_grab() {
	View *second = titled("remote-screen");
	if (second == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(client.said_line("POPUP DONE", mark) && server->popups.empty()
			&& screen.said_line("KEYBOARD ENTER", screen_mark))) {
		return *wait;
	}
	check(client.said_line("POPUP DONE", mark), "a press on a title bar ends the popup's grab");
	check(server->popups.empty(), "and the compositor holds no popup");
	check(server->focus.focused_view() == second, "the window is focused");
	check(server->seat->keyboard_state.focused_surface == second->surface(),
		"and the keyboard is with it, not with the popup's client");
	check(screen.said_line("KEYBOARD ENTER", screen_mark), "which was told so");
	return after(100);
}

Result popup_before_empty_canvas() {
	open_popup_on_first_window();
	return after(400);
}

Result empty_canvas_pressed() {
	if (auto wait = wait_for(popup_is_open())) {
		return *wait;
	}
	check(popup_is_open(), "the popup is open");
	click(empty_canvas.x, empty_canvas.y);
	return after(400);
}

Result empty_canvas_press_ended_the_grab() {
	View *first = remote_drawn_view();
	if (first == nullptr) {
		return finish();
	}
	if (auto wait = wait_for(client.said_line("POPUP DONE", mark) && server->popups.empty())) {
		return *wait;
	}
	check(client.said_line("POPUP DONE", mark), "a press on the empty canvas ends the popup's grab");
	check(server->popups.empty(), "and the compositor holds no popup");
	check(server->seat->keyboard_state.focused_surface == first->surface(),
		"the keyboard is with the focused window");
	return after(100);
}

Result popup_before_tap() {
	attach_touchscreen();
	open_popup_on_first_window();
	return after(400);
}

// A tap on the canvas is the same press, from a finger.
Result tap_on_empty_canvas() {
	if (auto wait = wait_for(popup_is_open())) {
		return *wait;
	}
	check(popup_is_open(), "the popup is open");
	finger_down(1, empty_canvas.x, empty_canvas.y);
	finger_up(1);
	return after(400);
}

Result tap_ended_the_grab() {
	if (auto wait = wait_for(client.said_line("POPUP DONE", mark) && server->popups.empty())) {
		return *wait;
	}
	check(client.said_line("POPUP DONE", mark), "a tap on the empty canvas ends the popup's grab");
	check(server->popups.empty(), "and the compositor holds no popup");
	return after(100);
}

Result screen_window_asks_for_fullscreen() {
	mark = screen.said().size();
	screen.signal(SIGUSR2);
	return after(500);
}

// The picture is scaled to the output keeping its shape: it fits the height
// here, between two black bars of the same width.
bool fullscreen_drawn(const Image &shot) {
	// Output 640 x 360 logical, 1280 x 720 pixels; the picture 320 x 200 scales to 576 x 360 logical.
	int left = 64;
	int zoom_x1000 = 3600; // physical pixels per picture pixel, in thousandths
	auto at = [&](int px, int py) {
		return rgb(shot, left + px * zoom_x1000 / 1000, py * zoom_x1000 / 1000);
	};
	return at(20, 20) == 0x3366cc && at(300, 20) == 0xcc6633 && at(20, 180) == 0x33cc66
		&& at(300, 180) == 0x9933cc;
}

Result screen_fits_the_output() {
	if (auto wait = wait_for(screen.said_line("CONFIGURE 640 360 1 0 1", mark) && settled())) {
		return *wait;
	}
	if (auto wait = shot_until("fullscreen", fullscreen_drawn)) {
		return *wait;
	}
	std::optional<Image> shot = read_shot("fullscreen");
	check(shot.has_value(), "the screen was shot");
	if (!shot) {
		return finish();
	}
	check(fullscreen_drawn(*shot), "the picture is drawn scaled to the output, its shape kept");
	check(rgb(*shot, 20, 360) == 0 && rgb(*shot, 60, 100) == 0
			&& rgb(*shot, 1260, 360) == 0 && rgb(*shot, 1220, 700) == 0,
		"between black bars, though the window asked for grey ones");
	check(rgb(*shot, 70, 360) != 0 && rgb(*shot, 1210, 360) != 0, "and nothing of the picture is cut off");
	return after(100);
}

} // namespace

int main() {
	if (!begin("remotewindow", {"CANVAS_REMOTE_WINDOW_CLIENT", "CANVAS_LOCK_CLIENT",
			"CANVAS_SEAT_CLIENT"})) {
		return 2;
	}
	// A headless run is no login: a stub systemctl keeps the machine's user
	// manager out of the lock.
	std::string stubs = scratch_dir("bin");
	write_script(stubs + "/systemctl", "#!/usr/bin/env bash\nexit 0\n");
	put_first_on_path(stubs);
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	std::vector<Step> steps = {
		{"devices", devices, true},
		{"output scale two", output_scale_two, true},
		{"window starts", window_starts, true},
		{"window maps", window_maps, true},
		{"drawn one to one", drawn_one_to_one},
		{"remote_drawn has no title bar", remote_drawn_has_no_title_bar},
		{"picture repainted", picture_repainted},
		{"only the rectangle changed", only_the_rectangle_changed},
		{"pointer enters", pointer_enters},
		{"pointer entered", pointer_entered},
		{"cursor asked for", cursor_asked_for},
		{"pointer moves", pointer_moves},
		{"pointer moved", pointer_moved},
		{"button pressed", button_pressed},
		{"button arrived", button_arrived},
		{"wheel turned", wheel_turned},
		{"wheel arrived", wheel_arrived},
		{"touchpad scrolled", touchpad_scrolled},
		{"touchpad arrived", touchpad_arrived},
		{"keys typed", keys_typed},
		{"keys arrived", keys_arrived},
		{"popup press", popup_press},
		{"popup opened", popup_opened},
		{"popup drawn", popup_drawn},
		{"pointer into popup", pointer_into_popup},
		{"popup took pointer", popup_took_pointer},
		{"popup input", popup_input},
		{"reader starts", reader_starts},
		{"reader maps", reader_maps},
		{"reader beside first", reader_beside_first},
		{"press on the other client", press_on_other_client},
		{"popup dismissed", popup_dismissed},
		{"press focused the window", press_focused_the_window},
		{"reader told", reader_told},
		{"writer starts", writer_starts},
		{"writer owns", writer_owns},
		{"first window focused", first_window_focused},
		{"first window told", first_window_told},
		{"popup again", popup_again},
		{"keyboard moved under the grab", keyboard_moved_under_the_grab},
		{"popup closed by its client", popup_closed_by_its_client},
		{"popup before lock", popup_before_lock},
		{"session locks", session_locks},
		{"lock ended the grab", lock_ended_the_grab},
		{"password reached the locker", password_reached_the_locker},
		{"session unlocks", session_unlocks},
		{"popup before dialog", popup_before_dialog},
		{"dialog maps", dialog_maps},
		{"dialog ended the grab", dialog_ended_the_grab},
		{"dialog got the key", dialog_got_the_key},
		{"screen window starts", screen_window_starts},
		{"screen window maps", screen_window_maps},
		{"screen window has a title bar", screen_window_has_a_title_bar},
		{"windows apart", windows_apart},
		{"popup before title bar", popup_before_title_bar},
		{"title bar pressed", title_bar_pressed},
		{"title bar press ended the grab", title_bar_press_ended_the_grab},
		{"popup before empty canvas", popup_before_empty_canvas},
		{"empty canvas pressed", empty_canvas_pressed},
		{"empty canvas press ended the grab", empty_canvas_press_ended_the_grab},
		{"popup before tap", popup_before_tap},
		{"tap on empty canvas", tap_on_empty_canvas},
		{"tap ended the grab", tap_ended_the_grab},
		{"screen window asks for fullscreen", screen_window_asks_for_fullscreen},
		{"screen fits the output", screen_fits_the_output},
	};
	return run(options, std::move(steps), [] { wl_list_remove(&cursor_listener.link); });
}
