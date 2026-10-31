#pragma once

#include <xkbcommon/xkbcommon.h>

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "remote/account.h"

// The keys a remote session sends to a Mac (docs/intents/apps/remote-desktops.md, Keys): each
// key typed here becomes the key events RFB carries. Nothing here links wlroots.
namespace remote {

// One key event for the machine.
struct RemoteKey {
	std::uint32_t keysym = 0;
	bool down = false;

	constexpr bool operator==(const RemoteKey &) const = default;
};

// The keysyms Screen Sharing reads as the Mac's modifiers: Alt_L (and Super_L) as Command,
// Meta_L as Option, Control_L as Control.
inline constexpr std::uint32_t mac_control = XKB_KEY_Control_L;
inline constexpr std::uint32_t mac_command = XKB_KEY_Alt_L;
inline constexpr std::uint32_t mac_option = XKB_KEY_Meta_L;

// Turns each local key event into the remote's key events, one press and one release per key:
// the Mac repeats a held key itself.
//
// - A key goes as the symbol it types here. Modifier keys are told apart by their keycode, as
//   a layout may make Right Alt ISO_Level3_Shift: the account's Keys option says which Mac
//   modifier each is, and Shift keeps its side (Shift_L, Shift_R). Super is the compositor's,
//   so a Super key that arrives is not sent.
// - While Right Alt is held, which is the Mac's Option or Control, a key goes as the symbol it
//   types without Right Alt's own modifiers: the Mac applies the modifier itself. That symbol
//   is read from a copy of the keyboard's xkb state in which the modifiers a press of Right
//   Alt puts down (Level3 on a layout where it is ISO_Level3_Shift) are taken out, so a layout
//   that has no level 3 on it changes nothing.
// - Ctrl+Insert and Shift+Insert, the keys the compositor sends for Super+C and Super+V, are
//   Command+C and Command+V: the remote modifiers the local Ctrl and Shift put down are
//   released, Command is pressed, then the letter, then both are released, and the modifiers
//   the user still holds are put back. Only one of Ctrl and Shift may be in effect.
// - A release repeats the keysym its press sent, whatever the modifiers have become since, and a
//   release of a key whose press was not sent sends nothing.
class KeyMapper {
public:
	using Emit = std::function_ref<void(RemoteKey)>;

	explicit KeyMapper(Keys keys) : keys_(keys) {}

	// One key event. `keycode` is the xkb keycode (the evdev code plus 8). `state` is the
	// keyboard's xkb state on the compositor's keymap, as it is when the event arrives: the key's
	// own effect on the modifiers is not applied yet. The remote's events go to `emit`, in order.
	void key(xkb_state &state, xkb_keycode_t keycode, bool down, Emit emit);

	// Releases every remote key that is down, the latest pressed first, for when the keyboard
	// leaves: nothing stays down on the Mac.
	void release_all(Emit emit);

	// The keyboard comes in with the evdev keys `codes` down: the modifiers among them are
	// pressed on the remote, so what is typed with them still held is typed with them. Other
	// keys are not: their presses were not seen, and a key pressed alone would type.
	void hold_modifiers(std::span<const std::uint32_t> codes, Emit emit);

private:
	enum class Group { ctrl, left_alt, right_alt, left_shift, right_shift, super, other };

	struct Held {
		xkb_keycode_t keycode = 0;
		std::uint32_t keysym = 0;
		Group group = Group::other;
	};

	static Group group_of(xkb_keycode_t keycode);
	std::uint32_t modifier_keysym(Group group) const;
	// The key that stands for `keysym` on the remote was pressed by held_[index], and no earlier one.
	bool first_holder(std::size_t index) const;
	bool holds(xkb_keycode_t keycode) const;
	bool holds_keysym(std::uint32_t keysym) const;
	bool right_alt_held() const;
	void press(xkb_keycode_t keycode, Group group, std::uint32_t keysym, Emit emit);
	void release(xkb_keycode_t keycode, Emit emit);
	void clipboard_chord(std::uint32_t letter, Emit emit) const;

	Keys keys_;
	// The local keys down whose press was sent, in press order.
	std::vector<Held> held_;
};

} // namespace remote
