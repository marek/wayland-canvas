#include "remote/key_mapper.h"

#include <linux/input-event-codes.h>

#include <algorithm>

#include "core/handle.h"

namespace remote {

namespace {

// libxkbcommon numbers keys by their evdev code plus 8.
constexpr xkb_keycode_t evdev_offset = 8;

using StatePtr = Handle<xkb_state, xkb_state_unref>;

bool in_effect(xkb_state &state, const char *modifier) {
	return xkb_state_mod_name_is_active(&state, modifier, XKB_STATE_MODS_EFFECTIVE) > 0;
}

// The letter Command takes for the chord of the Insert key the modifiers in effect make: C for
// Ctrl+Insert, V for Shift+Insert, none for any other.
std::uint32_t chord_letter(xkb_state &state) {
	bool ctrl = in_effect(state, XKB_MOD_NAME_CTRL);
	bool shift = in_effect(state, XKB_MOD_NAME_SHIFT);
	if (ctrl == shift) {
		return XKB_KEY_NoSymbol;
	}
	return ctrl ? XKB_KEY_c : XKB_KEY_v;
}

// The symbol `keycode` types in `state` with the modifiers a press of Right Alt puts down taken
// out of the keys held.
std::uint32_t symbol_without_right_alt(xkb_state &state, xkb_keycode_t keycode) {
	StatePtr copy{xkb_state_new(xkb_state_get_keymap(&state))};
	if (copy == nullptr) {
		return xkb_state_key_get_one_sym(&state, keycode);
	}
	xkb_state_update_key(copy.get(), KEY_RIGHTALT + evdev_offset, XKB_KEY_DOWN);
	xkb_mod_mask_t own = xkb_state_serialize_mods(copy.get(), XKB_STATE_MODS_DEPRESSED);
	xkb_state_update_mask(copy.get(),
		xkb_state_serialize_mods(&state, XKB_STATE_MODS_DEPRESSED) & ~own,
		xkb_state_serialize_mods(&state, XKB_STATE_MODS_LATCHED),
		xkb_state_serialize_mods(&state, XKB_STATE_MODS_LOCKED),
		xkb_state_serialize_layout(&state, XKB_STATE_LAYOUT_DEPRESSED),
		xkb_state_serialize_layout(&state, XKB_STATE_LAYOUT_LATCHED),
		xkb_state_serialize_layout(&state, XKB_STATE_LAYOUT_LOCKED));
	return xkb_state_key_get_one_sym(copy.get(), keycode);
}

} // namespace

KeyMapper::Group KeyMapper::group_of(xkb_keycode_t keycode) {
	switch (keycode - evdev_offset) {
	case KEY_LEFTCTRL:
	case KEY_RIGHTCTRL:
		return Group::ctrl;
	case KEY_LEFTALT:
		return Group::left_alt;
	case KEY_RIGHTALT:
		return Group::right_alt;
	case KEY_LEFTSHIFT:
		return Group::left_shift;
	case KEY_RIGHTSHIFT:
		return Group::right_shift;
	case KEY_LEFTMETA:
	case KEY_RIGHTMETA:
		return Group::super;
	default:
		return Group::other;
	}
}

std::uint32_t KeyMapper::modifier_keysym(Group group) const {
	bool alt_command = keys_ == Keys::alt_command;
	switch (group) {
	case Group::ctrl:
		return alt_command ? mac_control : mac_command;
	case Group::left_alt:
		return alt_command ? mac_command : mac_option;
	case Group::right_alt:
		return alt_command ? mac_option : mac_control;
	case Group::left_shift:
		return XKB_KEY_Shift_L;
	case Group::right_shift:
		return XKB_KEY_Shift_R;
	case Group::super:
	case Group::other:
		break;
	}
	return XKB_KEY_NoSymbol;
}

bool KeyMapper::first_holder(std::size_t index) const {
	return std::none_of(held_.begin(), held_.begin() + static_cast<std::ptrdiff_t>(index),
		[&](const Held &earlier) { return earlier.keysym == held_[index].keysym; });
}

bool KeyMapper::holds(xkb_keycode_t keycode) const {
	return std::ranges::any_of(held_, [&](const Held &held) { return held.keycode == keycode; });
}

bool KeyMapper::holds_keysym(std::uint32_t keysym) const {
	return std::ranges::any_of(held_, [&](const Held &held) { return held.keysym == keysym; });
}

bool KeyMapper::right_alt_held() const {
	return std::ranges::any_of(held_, [](const Held &held) { return held.group == Group::right_alt; });
}

void KeyMapper::press(xkb_keycode_t keycode, Group group, std::uint32_t keysym, Emit emit) {
	bool already_down = holds_keysym(keysym);
	held_.push_back({.keycode = keycode, .keysym = keysym, .group = group});
	if (!already_down) {
		emit({.keysym = keysym, .down = true});
	}
}

void KeyMapper::release(xkb_keycode_t keycode, Emit emit) {
	auto held = std::ranges::find(held_, keycode, &Held::keycode);
	if (held == held_.end()) {
		return;
	}
	std::uint32_t keysym = held->keysym;
	held_.erase(held);
	// Another key may keep the same remote key down (Ctrl on both sides).
	if (!holds_keysym(keysym)) {
		emit({.keysym = keysym, .down = false});
	}
}

void KeyMapper::clipboard_chord(std::uint32_t letter, Emit emit) const {
	auto put_down_by_ctrl_or_shift = [](Group group) {
		return group == Group::ctrl || group == Group::left_shift || group == Group::right_shift;
	};
	for (std::size_t i = 0; i < held_.size(); i++) {
		if (put_down_by_ctrl_or_shift(held_[i].group) && first_holder(i)) {
			emit({.keysym = held_[i].keysym, .down = false});
		}
	}
	emit({.keysym = mac_command, .down = true});
	emit({.keysym = letter, .down = true});
	emit({.keysym = letter, .down = false});
	emit({.keysym = mac_command, .down = false});
	// What is held is put back: the modifiers released above, and Command if a key held it.
	for (std::size_t i = 0; i < held_.size(); i++) {
		bool released = put_down_by_ctrl_or_shift(held_[i].group) || held_[i].keysym == mac_command;
		if (released && first_holder(i)) {
			emit({.keysym = held_[i].keysym, .down = true});
		}
	}
}

void KeyMapper::key(xkb_state &state, xkb_keycode_t keycode, bool down, Emit emit) {
	if (!down) {
		release(keycode, emit);
		return;
	}
	if (holds(keycode)) {
		return;
	}
	Group group = group_of(keycode);
	if (group == Group::super) {
		return;
	}
	if (group != Group::other) {
		press(keycode, group, modifier_keysym(group), emit);
		return;
	}
	std::uint32_t keysym = right_alt_held() ? symbol_without_right_alt(state, keycode)
		: xkb_state_key_get_one_sym(&state, keycode);
	if (keysym == XKB_KEY_NoSymbol || keysym == XKB_KEY_Super_L || keysym == XKB_KEY_Super_R) {
		return;
	}
	if (keysym == XKB_KEY_Insert) {
		std::uint32_t letter = chord_letter(state);
		if (letter != XKB_KEY_NoSymbol) {
			clipboard_chord(letter, emit);
			return;
		}
	}
	press(keycode, group, keysym, emit);
}

void KeyMapper::release_all(Emit emit) {
	for (std::size_t i = held_.size(); i-- > 0;) {
		if (first_holder(i)) {
			emit({.keysym = held_[i].keysym, .down = false});
		}
	}
	held_.clear();
}

void KeyMapper::hold_modifiers(std::span<const std::uint32_t> codes, Emit emit) {
	for (std::uint32_t code : codes) {
		const xkb_keycode_t keycode = code + evdev_offset;
		const Group group = group_of(keycode);
		if (group == Group::other || group == Group::super || holds(keycode)) {
			continue;
		}
		press(keycode, group, modifier_keysym(group), emit);
	}
}

} // namespace remote
