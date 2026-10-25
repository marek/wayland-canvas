#pragma once

// Fake input devices. Each is announced on the headless backend's new_input,
// the path libinput's devices take, so what a scenario sends goes through
// the compositor's own device handling. Coordinates are output-local logical
// pixels on the first output, which is 1280 x 720 (screen_w, screen_h) unless
// the scenario adds one of another size. The pointer's go on past the first
// output's width onto an output laid beside it.

#include <cstdint>
#include <linux/input-event-codes.h>
#include <optional>
#include <span>
#include <string_view>
#include "core/geometry.h"
#include "core/wlr.h"

namespace harness {

inline constexpr int screen_w = 1280, screen_h = 720;

// Attaches the device; run() takes it away again.
void attach_keyboard();
void attach_pointer();
void attach_touchscreen();
void attach_tablet();

wlr_touch &touchscreen();

// The time stamped on fake events, in ms: each event moves it on by 8 ms and
// the driver by a second per step.
uint32_t event_time();
void advance_clock(uint32_t ms);
// Stamps events with the compositor's own clock from here on: for a run whose
// input is paced in real time, since gestures read their speed off the stamps.
void use_real_time();

// Takes the devices away: called by run().
void detach_devices();

void key(uint32_t code, bool pressed);
void tap(uint32_t code);
// Holds `modifiers` and taps `code`, then lets go in reverse.
void chord(uint32_t code, std::span<const uint32_t> modifiers = {});
// Types `c` on a US layout, shift included; a character it has no key for is
// skipped.
void type_char(char c);
void type_text(std::string_view text);

namespace mods {
inline constexpr uint32_t shift[] = {KEY_LEFTSHIFT};
inline constexpr uint32_t super[] = {KEY_LEFTMETA};
inline constexpr uint32_t super_shift[] = {KEY_LEFTMETA, KEY_LEFTSHIFT};
inline constexpr uint32_t super_ctrl[] = {KEY_LEFTMETA, KEY_LEFTCTRL};
inline constexpr uint32_t ctrl[] = {KEY_LEFTCTRL};
inline constexpr uint32_t ctrl_shift[] = {KEY_LEFTCTRL, KEY_LEFTSHIFT};
inline constexpr uint32_t super_ctrl_shift[] = {KEY_LEFTMETA, KEY_LEFTCTRL, KEY_LEFTSHIFT};
inline constexpr uint32_t super_alt[] = {KEY_LEFTMETA, KEY_LEFTALT};
inline constexpr uint32_t alt[] = {KEY_LEFTALT};
} // namespace mods

void move_to(double x, double y);
// The pointer moves by (dx, dy) layout px, as a mouse's relative motion does.
void move_by(double dx, double dy);
void button(uint32_t code, bool pressed);
void click(double x, double y, uint32_t code = BTN_LEFT);
// Presses at (x0, y0), moves to (x1, y1) in ten steps and lets go.
void drag(double x0, double y0, double x1, double y1);
// A touchpad swipe through the entry points libinput's events reach, in
// `steps` updates; `cancelled` ends it as libinput's cancelled swipe.
void swipe(int fingers, double dx, double dy, int steps = 10, bool cancelled = false);
// A pinch in `steps` updates ending on `scale`, the same way.
void pinch(int fingers, double scale, int steps = 10);
// The same in pieces, through the pointer device's events as libinput's
// reach the compositor (with what it does before a gesture starts), for a
// scenario that paces a gesture itself. A pinch's scale is the whole gesture's.
void touchpad_swipe_begin(int fingers);
void touchpad_swipe_update(int fingers, double dx, double dy);
void touchpad_swipe_end(bool cancelled = false);
void touchpad_pinch_begin(int fingers);
void touchpad_pinch_update(int fingers, double scale);
void touchpad_pinch_end(bool cancelled = false);
// Fingers resting on the touchpad without moving: a hold.
void touchpad_hold_begin(int fingers);
void touchpad_hold_end(bool cancelled = false);
// A vertical two-finger scroll tick, as a touchpad with natural scrolling
// sends it.
void touchpad_scroll(double delta);
// A mouse wheel's vertical notches, in 120ths of a notch: 120 is one notch
// away from the user (down the page), negative the other way.
void wheel(int units);

void finger_down(int32_t id, double x, double y);
void touch_frame();
// Fingers moving together share one frame, as libinput sends them.
void finger_move(int32_t id, double x, double y, bool frame = true);
void finger_up(int32_t id);
// Fingers starting at `from`, moved together by (dx, dy), then lifted.
void fingers_drag(std::span<const Point> from, double dx, double dy, int steps = 10);

void pen_proximity(double x, double y, bool in);
void pen_move(double x, double y, std::optional<double> pressure = std::nullopt,
	std::optional<Point> tilt = std::nullopt);
void pen_tip(double x, double y, bool down);
void pen_button(uint32_t code, bool pressed);

} // namespace harness
