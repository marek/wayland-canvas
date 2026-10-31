// Unit tests for src/remote/key_mapper.cpp: the keys a Mac gets for the keys typed here, on
// keymaps xkbcommon builds from names (rules evdev) as the compositor's is built. Each case
// drives a keyboard the way a Wayland client sees one: the mapper meets a key before the
// modifiers it changes are applied. Run via `meson test` (test 'remote-keys').

#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon.h>

#include <cstdint>
#include <cstdlib>
#include <format>
#include <source_location>
#include <string>
#include <vector>

#include "check.h"
#include "core/handle.h"
#include "remote/key_mapper.h"

namespace {

using unit::check;
using namespace remote;

using Events = std::vector<RemoteKey>;

constexpr std::uint32_t evdev_offset = 8;
// An evdev code the keymaps have no key for.
constexpr std::uint32_t no_such_key = 5000;

RemoteKey down(std::uint32_t keysym) {
	return {.keysym = keysym, .down = true};
}

RemoteKey up(std::uint32_t keysym) {
	return {.keysym = keysym, .down = false};
}

std::string show(const Events &events) {
	std::string text;
	for (const RemoteKey &event : events) {
		char name[64] = {};
		xkb_keysym_get_name(event.keysym, name, sizeof name);
		text += std::format("{}{} ", name, event.down ? '+' : '-');
	}
	return text;
}

void expect(const Events &got, const Events &want,
	std::source_location where = std::source_location::current()) {
	check(got == want, std::format("got [ {}], expected [ {}]", show(got), show(want)), where);
}

// A keyboard of one layout and a mapper, as a session's window has them.
class Keyboard {
public:
	Keyboard(const char *layout, const char *variant, const char *options, Keys keys) :
		mapper_(keys), context_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {
		xkb_rule_names names{.rules = "evdev", .model = "pc105", .layout = layout,
			.variant = variant, .options = options};
		keymap_.reset(xkb_keymap_new_from_names(context_.get(), &names, XKB_KEYMAP_COMPILE_NO_FLAGS));
		if (keymap_ == nullptr) {
			check(false, std::format("the {} keymap compiles", layout));
			std::exit(unit::summary());
		}
		state_.reset(xkb_state_new(keymap_.get()));
	}

	explicit Keyboard(Keys keys) : Keyboard("us", "", "", keys) {}

	// A key goes to the mapper, then into the state its modifiers are kept in.
	Events press(std::uint32_t code) { return send(code, true, true); }
	Events release(std::uint32_t code) { return send(code, false, true); }

	// What the compositor sends for Super+C and Super+V: only `modifier` depressed, the Insert
	// key pressed and released, and the modifiers held put back. No key of the modifier's
	// own is pressed.
	Events chord(const char *modifier) {
		xkb_mod_mask_t held = xkb_state_serialize_mods(state_.get(), XKB_STATE_MODS_DEPRESSED);
		xkb_mod_index_t index = xkb_keymap_mod_get_index(keymap_.get(), modifier);
		xkb_state_update_mask(state_.get(), 1u << index, 0, 0, 0, 0, 0);
		Events events = send(KEY_INSERT, true, false);
		for (const RemoteKey &key : send(KEY_INSERT, false, false)) {
			events.push_back(key);
		}
		xkb_state_update_mask(state_.get(), held, 0, 0, 0, 0, 0);
		return events;
	}

	// The keyboard comes into the session's windows with `codes` held down.
	Events enter(const std::vector<std::uint32_t> &codes) {
		Events events;
		mapper_.hold_modifiers(codes, [&](RemoteKey key) { events.push_back(key); });
		return events;
	}

	// The keyboard leaves the session's windows.
	Events leave() {
		Events events;
		mapper_.release_all([&](RemoteKey key) { events.push_back(key); });
		return events;
	}

	// What the key types now.
	std::uint32_t types(std::uint32_t code) {
		return xkb_state_key_get_one_sym(state_.get(), code + evdev_offset);
	}

private:
	Events send(std::uint32_t code, bool pressed, bool into_state) {
		Events events;
		mapper_.key(*state_, code + evdev_offset, pressed,
			[&](RemoteKey key) { events.push_back(key); });
		if (into_state) {
			xkb_state_update_key(state_.get(), code + evdev_offset,
				pressed ? XKB_KEY_DOWN : XKB_KEY_UP);
		}
		return events;
	}

	KeyMapper mapper_;
	Handle<xkb_context, xkb_context_unref> context_;
	Handle<xkb_keymap, xkb_keymap_unref> keymap_;
	Handle<xkb_state, xkb_state_unref> state_;
};

// Each local modifier key is the Mac's modifier the Keys option names, from either side.
void modifiers_follow_the_keys_option() {
	struct Row {
		std::uint32_t key;
		std::uint32_t alt_command;
		std::uint32_t ctrl_command;
	};
	const Row rows[] = {
		{KEY_LEFTCTRL, mac_control, mac_command},
		{KEY_RIGHTCTRL, mac_control, mac_command},
		{KEY_LEFTALT, mac_command, mac_option},
		{KEY_RIGHTALT, mac_option, mac_control},
		{KEY_LEFTSHIFT, XKB_KEY_Shift_L, XKB_KEY_Shift_L},
		{KEY_RIGHTSHIFT, XKB_KEY_Shift_R, XKB_KEY_Shift_R},
	};
	for (const char *layout : {"us", "de"}) {
		for (Keys keys : {Keys::alt_command, Keys::ctrl_command}) {
			for (const Row &row : rows) {
				Keyboard board(layout, "", "", keys);
				std::uint32_t mac = keys == Keys::alt_command ? row.alt_command : row.ctrl_command;
				expect(board.press(row.key), {down(mac)});
				expect(board.release(row.key), {up(mac)});
			}
		}
	}
}

void the_three_mac_modifiers_are_the_keysyms_screen_sharing_reads() {
	check(mac_control == XKB_KEY_Control_L, "Control is Control_L");
	check(mac_command == XKB_KEY_Alt_L, "Command is Alt_L");
	check(mac_option == XKB_KEY_Meta_L, "Option is Meta_L");
}

// Both Ctrl keys are one Mac key: it goes up when the last of them does.
void two_keys_for_one_modifier_hold_it_together() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_LEFTCTRL), {down(mac_control)});
	expect(board.press(KEY_RIGHTCTRL), {});
	expect(board.release(KEY_LEFTCTRL), {});
	expect(board.release(KEY_RIGHTCTRL), {up(mac_control)});

	Keyboard other(Keys::ctrl_command);
	expect(other.press(KEY_RIGHTCTRL), {down(mac_command)});
	expect(other.press(KEY_LEFTCTRL), {});
	expect(other.release(KEY_RIGHTCTRL), {});
	expect(other.release(KEY_LEFTCTRL), {up(mac_command)});
}

void a_key_goes_as_the_symbol_it_types_here() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_A), {down(XKB_KEY_a)});
	expect(board.release(KEY_A), {up(XKB_KEY_a)});

	Keyboard german("de", "", "", Keys::alt_command);
	check(german.types(KEY_Z) == XKB_KEY_y, "the key at Z types y on a German layout");
	expect(german.press(KEY_Z), {down(XKB_KEY_y)});
	expect(german.release(KEY_Z), {up(XKB_KEY_y)});

	// Keys the layout gives no symbol send nothing, and so do their releases.
	expect(board.press(no_such_key), {});
	expect(board.release(no_such_key), {});
}

void a_symbol_typed_with_shift_goes_with_shift_down() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_LEFTSHIFT), {down(XKB_KEY_Shift_L)});
	expect(board.press(KEY_A), {down(XKB_KEY_A)});
	// The release names the press's symbol although Shift is up by then.
	expect(board.release(KEY_LEFTSHIFT), {up(XKB_KEY_Shift_L)});
	expect(board.release(KEY_A), {up(XKB_KEY_A)});

	Keyboard other(Keys::ctrl_command);
	expect(other.press(KEY_RIGHTSHIFT), {down(XKB_KEY_Shift_R)});
	expect(other.press(KEY_1), {down(XKB_KEY_exclam)});
	expect(other.release(KEY_1), {up(XKB_KEY_exclam)});
	expect(other.release(KEY_RIGHTSHIFT), {up(XKB_KEY_Shift_R)});
}

void a_modifier_chord_goes_as_the_macs_modifier_and_the_symbol() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_LEFTALT), {down(mac_command)});
	expect(board.press(KEY_C), {down(XKB_KEY_c)});
	expect(board.release(KEY_C), {up(XKB_KEY_c)});
	expect(board.release(KEY_LEFTALT), {up(mac_command)});

	Keyboard other(Keys::ctrl_command);
	expect(other.press(KEY_LEFTCTRL), {down(mac_command)});
	expect(other.press(KEY_C), {down(XKB_KEY_c)});
	expect(other.release(KEY_C), {up(XKB_KEY_c)});
	expect(other.release(KEY_LEFTCTRL), {up(mac_command)});
}

void super_is_never_sent() {
	for (Keys keys : {Keys::alt_command, Keys::ctrl_command}) {
		Keyboard board(keys);
		expect(board.press(KEY_LEFTMETA), {});
		expect(board.press(KEY_A), {down(XKB_KEY_a)});
		expect(board.release(KEY_A), {up(XKB_KEY_a)});
		expect(board.release(KEY_LEFTMETA), {});
		expect(board.press(KEY_RIGHTMETA), {});
		expect(board.release(KEY_RIGHTMETA), {});
		expect(board.leave(), {});
	}

	// A key a layout makes Super is not sent either.
	Keyboard board("us", "", "caps:super", Keys::alt_command);
	check(board.types(KEY_CAPSLOCK) == XKB_KEY_Super_L, "the layout makes Caps Lock a Super");
	expect(board.press(KEY_CAPSLOCK), {});
	expect(board.release(KEY_CAPSLOCK), {});
}

// Right Alt as ISO_Level3_Shift is the Mac's modifier and the key goes as its base symbol.
void right_alt_as_level_three_is_option_and_the_base_symbol() {
	struct Layout {
		const char *layout;
		const char *variant;
		std::uint32_t key;
		std::uint32_t level_three;
		std::uint32_t base;
	};
	const Layout layouts[] = {
		{"de", "", KEY_Q, XKB_KEY_at, XKB_KEY_q},
		{"de", "", KEY_E, XKB_KEY_EuroSign, XKB_KEY_e},
		{"us", "intl", KEY_E, XKB_KEY_eacute, XKB_KEY_e},
	};
	for (const Layout &row : layouts) {
		Keyboard board(row.layout, row.variant, "", Keys::alt_command);
		expect(board.press(KEY_RIGHTALT), {down(mac_option)});
		check(board.types(row.key) == row.level_three,
			std::format("{} types its level 3 symbol with Right Alt held", row.layout));
		expect(board.press(row.key), {down(row.base)});
		expect(board.release(row.key), {up(row.base)});
		expect(board.release(KEY_RIGHTALT), {up(mac_option)});
		// Right Alt up: the key is its plain symbol again, and goes as it.
		expect(board.press(row.key), {down(row.base)});
		expect(board.release(row.key), {up(row.base)});
	}

	// Shift stays: level 4 goes as the shifted base symbol.
	Keyboard board("de", "", "", Keys::alt_command);
	expect(board.press(KEY_RIGHTALT), {down(mac_option)});
	expect(board.press(KEY_LEFTSHIFT), {down(XKB_KEY_Shift_L)});
	expect(board.press(KEY_Q), {down(XKB_KEY_Q)});
	expect(board.release(KEY_Q), {up(XKB_KEY_Q)});

	// Right Alt is Control under the other option, and the key goes the same way.
	Keyboard other("de", "", "", Keys::ctrl_command);
	expect(other.press(KEY_RIGHTALT), {down(mac_control)});
	expect(other.press(KEY_Q), {down(XKB_KEY_q)});
	expect(other.release(KEY_Q), {up(XKB_KEY_q)});
	expect(other.release(KEY_RIGHTALT), {up(mac_control)});
}

// The release names the symbol the press sent, though Right Alt went up first.
void a_key_released_after_right_alt_releases_its_own_symbol() {
	Keyboard board("de", "", "", Keys::alt_command);
	expect(board.press(KEY_RIGHTALT), {down(mac_option)});
	expect(board.press(KEY_Q), {down(XKB_KEY_q)});
	expect(board.release(KEY_RIGHTALT), {up(mac_option)});
	expect(board.release(KEY_Q), {up(XKB_KEY_q)});
}

// A layout with no level 3 on Right Alt types the same symbols with it held.
void right_alt_on_a_layout_without_level_three_changes_no_symbol() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_RIGHTALT), {down(mac_option)});
	expect(board.press(KEY_A), {down(XKB_KEY_a)});
	expect(board.release(KEY_A), {up(XKB_KEY_a)});
	expect(board.press(KEY_LEFTSHIFT), {down(XKB_KEY_Shift_L)});
	expect(board.press(KEY_B), {down(XKB_KEY_B)});
}

// Level 3 that Right Alt does not hold is the layout's: the symbol goes as typed.
void level_three_without_right_alt_is_typed_as_it_is() {
	Keyboard board("de", "", "lv3:caps_switch", Keys::alt_command);
	board.press(KEY_CAPSLOCK);
	check(board.types(KEY_Q) == XKB_KEY_at, "Caps Lock holds level 3 on this layout");
	expect(board.press(KEY_Q), {down(XKB_KEY_at)});
	expect(board.release(KEY_Q), {up(XKB_KEY_at)});
}

void ctrl_insert_is_command_c_with_the_modifiers_put_back() {
	// Ctrl held: Control is released, Command c goes, Control is back.
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_LEFTCTRL), {down(mac_control)});
	expect(board.press(KEY_INSERT), {
		up(mac_control),
		down(mac_command), down(XKB_KEY_c), up(XKB_KEY_c), up(mac_command),
		down(mac_control),
	});
	expect(board.release(KEY_INSERT), {});
	expect(board.release(KEY_LEFTCTRL), {up(mac_control)});

	// Under the other option Ctrl is Command already: it is released and pressed again.
	Keyboard other(Keys::ctrl_command);
	expect(other.press(KEY_RIGHTCTRL), {down(mac_command)});
	expect(other.press(KEY_INSERT), {
		up(mac_command),
		down(mac_command), down(XKB_KEY_c), up(XKB_KEY_c), up(mac_command),
		down(mac_command),
	});
	expect(other.release(KEY_INSERT), {});
	expect(other.release(KEY_RIGHTCTRL), {up(mac_command)});
}

void shift_insert_is_command_v_with_the_modifiers_put_back() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_RIGHTSHIFT), {down(XKB_KEY_Shift_R)});
	expect(board.press(KEY_INSERT), {
		up(XKB_KEY_Shift_R),
		down(mac_command), down(XKB_KEY_v), up(XKB_KEY_v), up(mac_command),
		down(XKB_KEY_Shift_R),
	});
	expect(board.release(KEY_INSERT), {});
	expect(board.release(KEY_RIGHTSHIFT), {up(XKB_KEY_Shift_R)});
}

// Super+C and Super+V reach the session as a modifier set by the compositor and an Insert
// key, with no key of the modifier's own: nothing was down, so nothing is put back.
void the_compositors_chords_are_command_c_and_command_v() {
	for (Keys keys : {Keys::alt_command, Keys::ctrl_command}) {
		Keyboard board(keys);
		expect(board.press(KEY_LEFTMETA), {});
		expect(board.chord(XKB_MOD_NAME_CTRL), {
			down(mac_command), down(XKB_KEY_c), up(XKB_KEY_c), up(mac_command),
		});
		expect(board.chord(XKB_MOD_NAME_SHIFT), {
			down(mac_command), down(XKB_KEY_v), up(XKB_KEY_v), up(mac_command),
		});
		expect(board.release(KEY_LEFTMETA), {});
		expect(board.leave(), {});
	}
}

// The user holds keys of their own while the compositor sends the chord.
void the_modifiers_the_user_holds_are_put_back_after_a_chord() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_RIGHTCTRL), {down(mac_control)});
	expect(board.press(KEY_LEFTCTRL), {});
	expect(board.press(KEY_LEFTSHIFT), {down(XKB_KEY_Shift_L)});
	expect(board.press(KEY_RIGHTSHIFT), {down(XKB_KEY_Shift_R)});
	expect(board.chord(XKB_MOD_NAME_CTRL), {
		up(mac_control), up(XKB_KEY_Shift_L), up(XKB_KEY_Shift_R),
		down(mac_command), down(XKB_KEY_c), up(XKB_KEY_c), up(mac_command),
		down(mac_control), down(XKB_KEY_Shift_L), down(XKB_KEY_Shift_R),
	});
	expect(board.leave(), {
		up(XKB_KEY_Shift_R), up(XKB_KEY_Shift_L), up(mac_control),
	});
}

// Alt is not Ctrl or Shift: Option stays down through the chord, and Command, which Left Alt
// holds under the default option, is put back.
void other_modifiers_are_not_taken_up_by_a_chord() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_RIGHTALT), {down(mac_option)});
	expect(board.chord(XKB_MOD_NAME_SHIFT), {
		down(mac_command), down(XKB_KEY_v), up(XKB_KEY_v), up(mac_command),
	});
	expect(board.release(KEY_RIGHTALT), {up(mac_option)});

	Keyboard other(Keys::alt_command);
	expect(other.press(KEY_LEFTALT), {down(mac_command)});
	expect(other.chord(XKB_MOD_NAME_CTRL), {
		down(mac_command), down(XKB_KEY_c), up(XKB_KEY_c), up(mac_command),
		down(mac_command),
	});
	expect(other.release(KEY_LEFTALT), {up(mac_command)});
}

// Insert with neither modifier, or with both, is the Insert key.
void insert_without_exactly_one_of_ctrl_and_shift_is_insert() {
	Keyboard board(Keys::alt_command);
	expect(board.press(KEY_INSERT), {down(XKB_KEY_Insert)});
	expect(board.release(KEY_INSERT), {up(XKB_KEY_Insert)});

	expect(board.press(KEY_LEFTCTRL), {down(mac_control)});
	expect(board.press(KEY_LEFTSHIFT), {down(XKB_KEY_Shift_L)});
	expect(board.press(KEY_INSERT), {down(XKB_KEY_Insert)});
	expect(board.release(KEY_INSERT), {up(XKB_KEY_Insert)});
}

// A press and a release only: a key held when the keyboard left, or one the chord took, has
// no release to send.
void a_release_without_a_sent_press_sends_nothing() {
	Keyboard board(Keys::alt_command);
	expect(board.release(KEY_LEFTCTRL), {});
	expect(board.release(KEY_A), {});

	// The same key pressed twice is one press.
	expect(board.press(KEY_A), {down(XKB_KEY_a)});
	expect(board.press(KEY_A), {});
	expect(board.release(KEY_A), {up(XKB_KEY_a)});
	expect(board.release(KEY_A), {});
}

// release_all leaves nothing down, however the keys were pressed and in what order.
void release_all_after_a_stuck_sequence_releases_every_key() {
	Keyboard board(Keys::alt_command);
	board.press(KEY_LEFTCTRL);
	board.press(KEY_RIGHTCTRL);
	board.press(KEY_LEFTALT);
	board.press(KEY_RIGHTSHIFT);
	board.press(KEY_A);
	board.press(KEY_B);
	board.release(KEY_B);
	board.press(KEY_LEFTMETA);
	// Shift is down, so the letters are capitals.
	expect(board.leave(), {
		up(XKB_KEY_A), up(XKB_KEY_Shift_R), up(mac_command), up(mac_control),
	});
	expect(board.leave(), {});

	// What was released stays released, and the keys work again once the keyboard's own
	// state has them up.
	for (std::uint32_t key : {KEY_A, KEY_LEFTCTRL, KEY_RIGHTCTRL, KEY_LEFTALT, KEY_RIGHTSHIFT, KEY_LEFTMETA}) {
		expect(board.release(key), {});
	}
	expect(board.press(KEY_A), {down(XKB_KEY_a)});
	expect(board.release(KEY_A), {up(XKB_KEY_a)});
}

// A chord leaves the modifiers it put back down, and release_all takes them up.
void release_all_after_a_chord_releases_the_modifiers_it_put_back() {
	Keyboard board(Keys::alt_command);
	board.press(KEY_LEFTCTRL);
	board.press(KEY_INSERT);
	expect(board.leave(), {up(mac_control)});
	expect(board.release(KEY_INSERT), {});
}

// The keyboard comes in with Alt held: the Mac has Command pressed again, and nothing else, so
// what is typed next is Command+A, not a.
void modifiers_held_at_an_enter_are_pressed_again() {
	Keyboard board(Keys::alt_command);
	expect(board.enter({KEY_LEFTALT, KEY_B, KEY_LEFTMETA, KEY_LEFTCTRL}), {down(mac_command), down(mac_control)});
	expect(board.press(KEY_A), {down(XKB_KEY_a)});
	expect(board.release(KEY_A), {up(XKB_KEY_a)});
	expect(board.enter({KEY_LEFTALT}), {});
	expect(board.release(KEY_LEFTALT), {up(mac_command)});
	expect(board.release(KEY_LEFTCTRL), {up(mac_control)});
	expect(board.leave(), {});
}

// What an enter pressed, the keyboard leaving lets go: a surface that goes does the same.
void what_an_enter_pressed_is_let_go_at_the_leave() {
	Keyboard board(Keys::alt_command);
	board.enter({KEY_RIGHTSHIFT, KEY_LEFTALT});
	board.press(KEY_C);
	expect(board.leave(), {up(XKB_KEY_c), up(mac_command), up(XKB_KEY_Shift_R)});
	expect(board.leave(), {});
}

} // namespace

int main() {
	modifiers_follow_the_keys_option();
	the_three_mac_modifiers_are_the_keysyms_screen_sharing_reads();
	two_keys_for_one_modifier_hold_it_together();
	a_key_goes_as_the_symbol_it_types_here();
	a_symbol_typed_with_shift_goes_with_shift_down();
	a_modifier_chord_goes_as_the_macs_modifier_and_the_symbol();
	super_is_never_sent();
	right_alt_as_level_three_is_option_and_the_base_symbol();
	a_key_released_after_right_alt_releases_its_own_symbol();
	right_alt_on_a_layout_without_level_three_changes_no_symbol();
	level_three_without_right_alt_is_typed_as_it_is();
	ctrl_insert_is_command_c_with_the_modifiers_put_back();
	shift_insert_is_command_v_with_the_modifiers_put_back();
	the_compositors_chords_are_command_c_and_command_v();
	the_modifiers_the_user_holds_are_put_back_after_a_chord();
	other_modifiers_are_not_taken_up_by_a_chord();
	insert_without_exactly_one_of_ctrl_and_shift_is_insert();
	a_release_without_a_sent_press_sends_nothing();
	release_all_after_a_stuck_sequence_releases_every_key();
	release_all_after_a_chord_releases_the_modifiers_it_put_back();
	modifiers_held_at_an_enter_are_pressed_again();
	what_an_enter_pressed_is_let_go_at_the_leave();
	return unit::summary();
}
