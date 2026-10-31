// Unit tests for src/remote/surface_input.cpp: what a surface sends the machine as the pointer and
// the keyboard come to it, act on it and leave it. A press and a wheel step on a surface that shows
// no picture yet have no pixel to land on, so they send nothing; a release still goes, as it lets
// go of what the machine holds. A surface that goes while it holds a key and a button is told it
// lost both, which is what lets go of them; a keyboard that comes in with modifiers held presses
// them. Run via `meson test` (test 'remote-surface-input').

#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "check.h"
#include "core/handle.h"
#include "remote/surface_input.h"

namespace {

using unit::check;
using namespace remote;
using Log = std::vector<std::string>;

class Sink : public RemoteInput {
public:
	void pointer(const RemotePointer &pointer) override {
		log.push_back(std::format("pointer {},{} b{}", pointer.x, pointer.y, pointer.buttons));
	}
	void key(RemoteKey) override {}

	Log log;
};

// A picture of 100 by 50 pixels shown 1:1 in a window of the same size, on a 1000 by 500 screen.
PointerView shown() {
	return {.content = {0, 0, 100, 50}, .shown = {200, 100, 100, 50}, .screen_width = 1000, .screen_height = 500};
}

void a_press_on_a_surface_with_no_picture_sends_nothing() {
	PointerMapper mapper;
	Sink sink;
	SurfaceInput input(mapper, Keys::alt_command, sink);
	input.pointer_motion(shown(), {10, 10});
	input.pointer_button(PointerView{}, BTN_LEFT, true);
	check((sink.log == Log{"pointer 210,110 b0"}), "only the motion over the picture went, at its pixel");
}

void a_press_with_a_picture_goes_at_its_pixel() {
	PointerMapper mapper;
	Sink sink;
	SurfaceInput input(mapper, Keys::alt_command, sink);
	input.pointer_motion(shown(), {10, 10});
	input.pointer_button(shown(), BTN_LEFT, true);
	input.pointer_button(shown(), BTN_LEFT, false);
	check((sink.log == Log{"pointer 210,110 b0", "pointer 210,110 b1", "pointer 210,110 b0"}),
		"the press and the release went");
}

void the_release_of_a_press_the_picture_let_through_goes_when_the_picture_is_gone() {
	PointerMapper mapper;
	Sink sink;
	SurfaceInput input(mapper, Keys::alt_command, sink);
	input.pointer_motion(shown(), {10, 10});
	input.pointer_button(shown(), BTN_LEFT, true);
	input.pointer_button(PointerView{}, BTN_LEFT, false);
	check((sink.log == Log{"pointer 210,110 b0", "pointer 210,110 b1", "pointer 210,110 b0"}),
		"the Mac was let go of what it holds");
}

void the_wheel_over_a_surface_with_no_picture_sends_nothing() {
	PointerMapper mapper;
	Sink sink;
	SurfaceInput input(mapper, Keys::alt_command, sink);
	input.pointer_motion(shown(), {10, 10});
	input.scroll(PointerView{}, wl::Axis::vertical, 2);
	check((sink.log == Log{"pointer 210,110 b0"}), "no wheel button went down");
	input.scroll(shown(), wl::Axis::vertical, 1);
	check((sink.log == Log{"pointer 210,110 b0", "pointer 210,110 b16", "pointer 210,110 b0"}),
		"with a picture a step is the wheel's button down and up");
}

constexpr std::uint32_t evdev_offset = 8;

// What the machine was sent, one line each.
class Machine : public RemoteInput {
public:
	void pointer(const RemotePointer &pointer) override {
		log.push_back(std::format("pointer b{}", pointer.buttons));
	}
	void key(RemoteKey key) override {
		log.push_back(std::format("key {} {}", key.keysym, key.down ? "down" : "up"));
	}

	std::vector<std::string> log;
};

// A keyboard of the US layout, and the keys it is typed on.
class Board {
public:
	Board() : context_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {
		xkb_rule_names names{.rules = "evdev", .model = "pc105", .layout = "us"};
		keymap_.reset(xkb_keymap_new_from_names(context_.get(), &names, XKB_KEYMAP_COMPILE_NO_FLAGS));
		state_.reset(xkb_state_new(keymap_.get()));
	}

	wl::Key press(std::uint32_t code) {
		return {.code = code, .xkb_code = code + evdev_offset, .pressed = true, .state = state_.get()};
	}

private:
	Handle<xkb_context, xkb_context_unref> context_;
	Handle<xkb_keymap, xkb_keymap_unref> keymap_;
	Handle<xkb_state, xkb_state_unref> state_;
};

// The surface goes while a key and a button are held: it is told it lost the keyboard and the
// pointer, and the machine has both let go, the key before the button as the surface's own order.
void a_surface_that_goes_lets_go_of_a_key_and_a_button() {
	Machine machine;
	PointerMapper pointer;
	SurfaceInput input(pointer, Keys::alt_command, machine);
	Board board;
	input.pointer_button(shown(), BTN_LEFT, true);
	input.key(board.press(KEY_B));
	check((machine.log == Log{"pointer b1", std::format("key {} down", XKB_KEY_b)}), "the button and the key went down");
	input.keyboard_leave();
	input.pointer_leave();
	check((machine.log == Log{"pointer b1", std::format("key {} down", XKB_KEY_b),
			std::format("key {} up", XKB_KEY_b), "pointer b0"}),
		"both were let go");
	input.keyboard_leave();
	input.pointer_leave();
	check(machine.log.size() == 4, "and nothing is let go twice");
}

// A button held by another surface of the session is the shared pointer's, and goes up with the
// surface that is told the pointer left it.
void the_button_is_the_sessions_not_the_surfaces() {
	Machine machine;
	PointerMapper pointer;
	SurfaceInput first(pointer, Keys::alt_command, machine);
	SurfaceInput second(pointer, Keys::alt_command, machine);
	first.pointer_button(shown(), BTN_LEFT, true);
	second.pointer_leave();
	check((machine.log == Log{"pointer b1", "pointer b0"}), "the surface the pointer leaves lifts the button the session holds");
}

// The keyboard comes in with Alt and a letter held: the Alt is pressed on the machine, the letter
// is not, and what is typed next is typed with the Alt down.
void a_keyboard_that_comes_in_with_modifiers_presses_them() {
	Machine machine;
	PointerMapper pointer;
	SurfaceInput input(pointer, Keys::alt_command, machine);
	Board board;
	const std::vector<std::uint32_t> held = {KEY_LEFTALT, KEY_A, KEY_LEFTCTRL};
	input.keyboard_enter(held);
	check((machine.log == Log{"key 65513 down", "key 65507 down"}), "Alt and Ctrl were pressed, the letter was not");
	machine.log.clear();
	input.key(board.press(KEY_C));
	check((machine.log == Log{std::format("key {} down", XKB_KEY_c)}), "the next key is typed over them");
	machine.log.clear();
	input.keyboard_leave();
	check((machine.log == Log{std::format("key {} up", XKB_KEY_c), "key 65507 up", "key 65513 up"}),
		"and the leave lets go of them all");
}

void a_keyboard_that_comes_in_with_nothing_held_sends_nothing() {
	Machine machine;
	PointerMapper pointer;
	SurfaceInput input(pointer, Keys::alt_command, machine);
	input.keyboard_enter({});
	input.keyboard_enter(std::vector<std::uint32_t>{KEY_A, KEY_LEFTMETA});
	check(machine.log.empty(), "no modifier held, or only Super, which is never sent: nothing goes");
}

} // namespace

int main() {
	a_press_on_a_surface_with_no_picture_sends_nothing();
	a_press_with_a_picture_goes_at_its_pixel();
	the_release_of_a_press_the_picture_let_through_goes_when_the_picture_is_gone();
	the_wheel_over_a_surface_with_no_picture_sends_nothing();
	a_surface_that_goes_lets_go_of_a_key_and_a_button();
	the_button_is_the_sessions_not_the_surfaces();
	a_keyboard_that_comes_in_with_modifiers_presses_them();
	a_keyboard_that_comes_in_with_nothing_held_sends_nothing();
	return unit::summary();
}
