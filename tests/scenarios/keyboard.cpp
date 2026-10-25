// End-to-end keyboard scenario: canvas.conf's [input] keyboard names reach a
// real client (foot, typing into `cat`), live and from settings.set; names
// xkbcommon cannot compile are an error of their line with the keymap as it
// was; the key repeat reaches every keyboard. Writes only under $CANVAS_TMP.
#include <cmath>
#include <cstdlib>
#include <format>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include <string_view>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>
#include "canvas/camera.h"
#include "canvas/desktop.h"
#include "core/config.h"
#include "core/process.h"
#include "core/server.h"
#include "input/input.h"
#include "harness/check.h"
#include "harness/control.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "platform/output.h"
#include "windows/view.h"

using namespace harness;

namespace {

std::string canvas_conf; // this run's scratch canvas.conf
std::string typed;       // what the typing client's pty delivered to `cat`

// Saves `text` over canvas.conf the way an editor does: written beside,
// renamed over, so the inotify reload sees one whole file.
bool save_conf(const std::string &text) {
	std::string beside = canvas_conf + ".hand";
	return write_file(beside, text) && rename(beside.c_str(), canvas_conf.c_str()) == 0;
}

// canvas.conf with the line `key = value` of [input] rewritten.
std::string conf_with(std::string_view key, std::string_view value) {
	std::string text = read_text(canvas_conf);
	std::string name = std::format("\n{} =", key);
	std::size_t at = text.find(name);
	if (at == std::string::npos) {
		return text;
	}
	std::size_t end = text.find('\n', at + 1);
	text.replace(at + 1, end - at - 1, std::format("{} = {}", key, value));
	return text;
}

// The line number `key` has in canvas.conf.
int line_of_key(std::string_view key) {
	std::string text = read_text(canvas_conf);
	std::size_t at = text.find(std::format("\n{} =", key));
	if (at == std::string::npos) {
		return 0;
	}
	return 2 + count_of(std::string_view{text}.substr(0, at), "\n");
}

// The three keys S, D and F and a line end: a US layout reads "sdf", a Dvorak
// one "oeu", a Russian one "ыва".
void type_sdf() {
	tap(KEY_S);
	tap(KEY_D);
	tap(KEY_F);
	tap(KEY_ENTER);
}

bool typed_is(std::string_view lines) {
	return read_text(typed) == lines;
}

std::string conf_error_text() {
	return server->conf.errors().empty() ? std::string{} : server->conf.errors().front().text;
}

Result window_and_devices() {
	attach_keyboard();
	attach_pointer();
	typed = std::format("{}/typed", scratch());
	spawn(std::format("foot -T typer sh -c 'cat > {}'", typed).c_str());
	return after(300);
}

// No [input] line set: xkbcommon's default, a US layout, reaches the client.
Result us_by_default() {
	if (auto wait = wait_for(titled("typer") != nullptr)) {
		return *wait;
	}
	check(server->conf.resolved.keyboard_layout.empty(), "canvas.conf names no layout");
	if (auto wait = act_when(true, type_sdf)) {
		return *wait;
	}
	if (auto wait = wait_for(typed_is("sdf\n"))) {
		return *wait;
	}
	check(typed_is("sdf\n"), std::format("S, D, F type sdf on the default layout ({})",
		read_text(typed)));
	return after(100);
}

Result dvorak_variant_saved() {
	std::string text = conf_with("keyboard-layout", "us");
	std::size_t at = text.find("\nkeyboard-variant =");
	if (at != std::string::npos) {
		std::size_t end = text.find('\n', at + 1);
		text.replace(at + 1, end - at - 1, "keyboard-variant = dvorak");
	}
	save_conf(text);
	return after(300);
}

// The same keys now arrive as Dvorak's characters: the keymap reached the
// client live, with no restart.
Result dvorak_reached_the_client() {
	if (auto wait = act_when(server->conf.resolved.keyboard_variant == "dvorak", type_sdf)) {
		return *wait;
	}
	if (auto wait = wait_for(typed_is("sdf\noeu\n"))) {
		return *wait;
	}
	check(typed_is("sdf\noeu\n"), std::format(
		"canvas.conf's dvorak variant reached the client: S, D, F type oeu ({})",
		read_text(typed)));
	check(server->conf.errors().empty(), "a layout that compiles is no error");
	return after(100);
}

// A layout xkbcommon cannot compile: an error of its own line, hinted, and
// the keymap in force stays.
Result a_bad_layout_saved() {
	save_conf(conf_with("keyboard-layout", "no-such-layout"));
	return after(300);
}

Result the_bad_layout_is_an_error_of_its_line() {
	if (auto wait = act_when(!server->conf.errors().empty(), type_sdf)) {
		return *wait;
	}
	if (auto wait = wait_for(typed_is("sdf\noeu\noeu\n"))) {
		return *wait;
	}
	int line = line_of_key("keyboard-layout");
	check(line > 0 && server->conf.errors().front().line == line,
		std::format("the error is on the layout's line {} (line {})", line,
			server->conf.errors().front().line));
	check(conf_error_text().find("keyboard-layout 'no-such-layout'") != std::string::npos,
		std::format("it names the setting and the value ({})", conf_error_text()));
	check(server->hint.text().find("keyboard-layout 'no-such-layout'") != std::string::npos,
		std::format("it is hinted on reload ({})", server->hint.text()));
	check(typed_is("sdf\noeu\noeu\n"),
		std::format("the keymap in force stayed Dvorak ({})", read_text(typed)));
	return after(100);
}

// Fixed through settings.set, the real `msg` client: a text value over the
// control socket, with a layout switch and repeat settings beside it.
Result layouts_set_over_the_socket() {
	// One setting per request, one after the other: each rewrites the file.
	std::string set = "\"$WAYLAND_CANVAS_BIN\" msg settings.set";
	run_command(std::format(
		"{0} '{{\"keyboardLayout\":\"us,ru\"}}' && {0} '{{\"keyboardVariant\":\"\"}}'"
		" && {0} '{{\"keyboardOptions\":\"grp:menu_toggle\"}}'"
		" && {0} '{{\"repeatRate\":40}}' && {0} '{{\"repeatDelay\":200}}'", set),
		"set-keyboard");
	return after(400);
}

Result the_socket_answered() {
	if (auto wait = wait_for(command_done("set-keyboard")
			&& server->conf.resolved.repeat_delay == 200)) {
		return *wait;
	}
	check(command_code("set-keyboard") == 0,
		std::format("settings.set took text values ({})", command_err("set-keyboard")));
	check(server->conf.errors().empty(), "the file has no error after the edit");
	check(server->conf.resolved.keyboard_options == "grp:menu_toggle"
			&& server->conf.resolved.keyboard_variant.empty(),
		"the options were set and the variant cleared");
	run_msg("settings.get", "", "get-keyboard");
	return after(300);
}

Result the_layouts_reached_the_client() {
	if (auto wait = wait_for(command_done("get-keyboard"))) {
		return *wait;
	}
	if (auto wait = act_when(true, [] {
				type_sdf();
				tap(KEY_COMPOSE); // grp:menu_toggle: the Menu key switches to the Russian layout
				type_sdf();
			})) {
		return *wait;
	}
	const char *russian = "sdf\noeu\noeu\nsdf\nыва\n";
	if (auto wait = wait_for(typed_is(russian))) {
		return *wait;
	}
	JsonAnswer answer(command_out("get-keyboard"));
	JsonObject *input = answer.object() != nullptr
		&& json_object_has_member(answer.object(), "input")
		? json_object_get_object_member(answer.object(), "input") : nullptr;
	check(input != nullptr && member_string(input, "keyboardLayout") == "us,ru"
			&& member_int(input, "repeatRate") == 40,
		std::format("settings.get reports the [input] values ({})", command_out("get-keyboard")));
	check(!server->input.keyboards.empty(), "a keyboard is attached");
	for (const auto &keyboard : server->input.keyboards) {
		check(keyboard->wlr->keymap != nullptr
				&& xkb_keymap_num_layouts(keyboard->wlr->keymap) == 2,
			"every keyboard has the two-layout keymap");
		check(keyboard->wlr->repeat_info.rate == 40 && keyboard->wlr->repeat_info.delay == 200,
			"every keyboard repeats at 40 per second after 200 ms");
	}
	check(typed_is(russian), std::format(
		"us,ru: S, D, F type sdf, then ыва after the layout switch ({})", read_text(typed)));
	return after(100);
}

// Shortcuts on the second layout: Super+K, bound to the launcher, still
// opens it while the Russian layout is active, and a chord recorded there
// reads as the first layout's letter.
Result launcher_bound_to_super_k() {
	run_command("\"$WAYLAND_CANVAS_BIN\" msg settings.set "
		"'{\"action\":\"launcher\",\"keys\":[\"Super+K\"]}'", "set-launcher");
	return after(300);
}

Result super_k_on_the_russian_layout() {
	if (auto wait = wait_for(command_done("set-launcher"))) {
		return *wait;
	}
	check(command_code("set-launcher") == 0,
		std::format("the launcher took Super+K ({})", command_err("set-launcher")));
	check(!server->input.keyboards.empty()
			&& xkb_state_serialize_layout(server->input.keyboards.front()->wlr->xkb_state,
				XKB_STATE_LAYOUT_EFFECTIVE) == 1,
		"the Russian layout is the active one");
	chord(KEY_K, mods::super);
	check(server->launcher.is_open(),
		"Super+K opens the launcher while the Russian layout is active");
	chord(KEY_K, mods::super);
	check(!server->launcher.is_open(), "and closes it again");
	run_msg("shortcut.capture", "", "capture-on-ru");
	return after(500);
}

Result recorded_on_the_russian_layout() {
	if (auto wait = act_when(true, [] { chord(KEY_T, mods::super); })) {
		return *wait;
	}
	if (auto wait = wait_for(command_done("capture-on-ru"))) {
		return *wait;
	}
	check(command_out("capture-on-ru").find("\"keys\":\"Super+T\"") != std::string::npos,
		std::format("Super+T pressed on the Russian layout is recorded as Super+T ({})",
			command_out("capture-on-ru")));
	return after(100);
}

// The desktop the camera is coming to rest on: the zoom keys step faster
// than it eases, so the one it passes is not the one to read.
Desktop *desktop_ahead() {
	Output &out = output();
	return server->canvas.desktops.best_overlap(
		out.camera.destination().viewport(out.width, out.height));
}

// The scale of the desktop shown; 0 when the output shows none.
double shown_scale() {
	Desktop *desktop = desktop_ahead();
	return desktop != nullptr ? desktop->scale() : 0;
}

bool scale_is(double want) {
	return std::fabs(shown_scale() - want) < 1e-9;
}

// Whether the camera has come to rest on the desktop shown, at its scale.
bool camera_on_the_desktop() {
	Desktop *desktop = output().desktop_showing();
	if (desktop == nullptr || !settled()) {
		return false;
	}
	Camera want = camera_for_box(desktop->frame(), desktop->scale());
	Camera got = output().camera.current();
	return std::fabs(got.zoom - want.zoom) < 1e-9 && std::fabs(got.cx - want.cx) < 1
		&& std::fabs(got.cy - want.cy) < 1;
}

std::string scale_hint(int percent) {
	return std::format("Desktop {} · {} %", desktop_ahead()->number(), percent);
}

// Super+Equal and Super+Minus step the scale of the desktop shown by 10 %,
// on the Russian layout too (the Equal and Minus keys), and name the result
// as a settled pinch does.
Result zoom_keys() {
	check(desktop_ahead() != nullptr && scale_is(1.0),
		std::format("a desktop is shown at 100 % ({})", shown_scale()));
	chord(KEY_EQUAL, mods::super);
	check(scale_is(1.1), std::format("Super+Equal zooms in to 110 % ({})", shown_scale()));
	check(server->hint.text() == scale_hint(110),
		std::format("the hint names the new scale ({})", server->hint.text()));
	chord(KEY_MINUS, mods::super);
	chord(KEY_MINUS, mods::super);
	check(scale_is(0.9), std::format("Super+Minus twice zooms out to 90 % ({})", shown_scale()));
	return after(100);
}

Result the_camera_eased_to_the_scale() {
	if (auto wait = wait_for(camera_on_the_desktop())) {
		return *wait;
	}
	check(camera_on_the_desktop(), "the camera came to rest on the desktop at its new scale");
	return after(100);
}

// The zoom keys stop at the scale limits.
Result zoom_keys_stop_at_the_limits() {
	std::size_t desktops_before = server->canvas.desktops.size();
	for (int i = 0; i < 30; i++) {
		chord(KEY_EQUAL, mods::super);
	}
	check(scale_is(config::desktop_scale_max),
		std::format("Super+Equal stops at the largest scale ({})", shown_scale()));
	for (int i = 0; i < 30; i++) {
		chord(KEY_MINUS, mods::super);
	}
	check(scale_is(config::desktop_scale_min),
		std::format("Super+Minus stops at the smallest scale ({})", shown_scale()));
	for (int i = 0; i < 8; i++) {
		chord(KEY_EQUAL, mods::super);
	}
	check(scale_is(1.05), std::format("back up in 10 % steps ({})", shown_scale()));
	check(server->canvas.desktops.size() == desktops_before,
		"held keys scaled the one desktop and pinned no other");
	return after(100);
}

// Super+Ctrl with a wheel notch or a 2-finger scroll tick steps the scale the
// same way, scrolling up zooming in.
Result super_ctrl_scroll() {
	check(scale_is(1.05), std::format("the scale before the scroll is 105 % ({})", shown_scale()));
	key(KEY_LEFTMETA, true);
	key(KEY_LEFTCTRL, true);
	wheel(-120);
	check(scale_is(1.15), std::format("Super+Ctrl+wheel up zooms in one step ({})", shown_scale()));
	wheel(120);
	wheel(120);
	check(scale_is(0.95), std::format("two notches down zoom out two steps ({})", shown_scale()));
	wheel(-30);
	check(scale_is(0.95), "a quarter notch is no step yet");
	wheel(-30);
	wheel(-30);
	wheel(-30);
	check(scale_is(1.05), std::format("four quarter notches together are one step ({})",
		shown_scale()));
	touchpad_scroll(-30);
	check(scale_is(1.25), std::format("a 2-finger scroll of two travels is two steps ({})",
		shown_scale()));
	key(KEY_LEFTCTRL, false);
	key(KEY_LEFTMETA, false);
	return after(600);
}

Result the_scroll_scale_settled() {
	if (auto wait = wait_for(camera_on_the_desktop())) {
		return *wait;
	}
	check(camera_on_the_desktop(), "the camera came to rest on the scaled desktop");
	check(server->hint.text() == scale_hint(125),
		std::format("the hint names the scale ({})", server->hint.text()));
	return after(100);
}

// Super alone keeps looking away: the scroll moves the view and leaves the scale.
Result super_alone_looks_away() {
	Camera before = output().camera.destination();
	key(KEY_LEFTMETA, true);
	wheel(120);
	wheel(120);
	key(KEY_LEFTMETA, false);
	Camera after_scroll = output().camera.destination();
	check(scale_is(1.25), std::format("Super with a wheel leaves the scale ({})", shown_scale()));
	check(after_scroll.cy != before.cy, std::format(
		"and looks away: the view moved ({:.1f} to {:.1f})", before.cy, after_scroll.cy));
	return after(100);
}

// Far from every desktop, the view is free: a zoom key pins it as a desktop
// first, as a Super pinch does, then steps that desktop.
Result looked_far_away() {
	key(KEY_LEFTMETA, true);
	for (int i = 0; i < 60; i++) {
		wheel(120);
	}
	key(KEY_LEFTMETA, false);
	return after(600);
}

Result zoom_key_in_a_free_view() {
	if (auto wait = wait_for(settled())) {
		return *wait;
	}
	check(output().desktop_showing() == nullptr, "the view is free: no desktop is shown");
	std::size_t desktops_before = server->canvas.desktops.size();
	chord(KEY_EQUAL, mods::super);
	check(server->canvas.desktops.size() == desktops_before + 1,
		"a zoom key pinned the free view as a desktop");
	check(desktop_ahead() != nullptr && scale_is(1.35),
		std::format("and stepped it from 125 % to 135 % ({})", shown_scale()));
	check(server->hint.text() == scale_hint(135),
		std::format("the hint names the result ({})", server->hint.text()));
	return after(600);
}

Result the_pinned_desktop_is_shown() {
	if (auto wait = wait_for(camera_on_the_desktop())) {
		return *wait;
	}
	check(camera_on_the_desktop(), "the camera came to rest on the pinned desktop at its scale");
	return after(100);
}

Result quit() {
	return quit_by_msg();
}

} // namespace

int main() {
	if (!begin("keyboard", {"WAYLAND_CANVAS_BIN"})) {
		return 2;
	}
	canvas_conf = std::format("{}/xdg-config/wayland-canvas/canvas.conf", scratch());
	Options options;
	options.start_bar = false; // the suites never spawn the bar
	return run(options, {
		{"window and devices", window_and_devices},
		{"us by default", us_by_default},
		{"the dvorak variant saved", dvorak_variant_saved},
		{"dvorak reached the client", dvorak_reached_the_client},
		{"a bad layout saved", a_bad_layout_saved},
		{"the bad layout is an error of its line", the_bad_layout_is_an_error_of_its_line},
		{"layouts set over the socket", layouts_set_over_the_socket},
		{"the socket answered", the_socket_answered},
		{"the layouts reached the client", the_layouts_reached_the_client},
		{"the launcher bound to Super+K", launcher_bound_to_super_k},
		{"Super+K on the Russian layout", super_k_on_the_russian_layout},
		{"recorded on the Russian layout", recorded_on_the_russian_layout},
		{"the zoom keys", zoom_keys},
		{"the camera eased to the scale", the_camera_eased_to_the_scale},
		{"the zoom keys stop at the limits", zoom_keys_stop_at_the_limits},
		{"Super+Ctrl with a scroll", super_ctrl_scroll},
		{"the scroll scale settled", the_scroll_scale_settled},
		{"Super alone looks away", super_alone_looks_away},
		{"looked far away", looked_far_away},
		{"a zoom key in a free view", zoom_key_in_a_free_view},
		{"the pinned desktop is shown", the_pinned_desktop_is_shown},
		{"quit", quit},
	});
}
