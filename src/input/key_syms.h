#pragma once

#include <span>
#include <xkbcommon/xkbcommon.h>

// The symbols a key press is matched by: the ones it produces, then the ones
// at its base level, so Super+Shift+3 ('#' on a US layout) matches the digit
// chord '3' as well; then, while the active layout is not the first, the
// first layout's base ones, so Super+T works while a Russian layout is active
// (docs/intents/input/keyboard-and-pointer.md). The spans belong to
// xkbcommon's state and keymap and hold for the event being handled.
class KeySyms {
public:
	KeySyms(std::span<const xkb_keysym_t> produced, std::span<const xkb_keysym_t> base,
			std::span<const xkb_keysym_t> first = {})
		: produced_(produced), base_(base), first_(first) {
	}

	// The symbols of `keycode` as `state` has them after `produced`, the
	// ones the key press makes.
	static KeySyms of(xkb_state *state, xkb_keymap *keymap, xkb_keycode_t keycode,
			std::span<const xkb_keysym_t> produced) {
		xkb_layout_index_t active = xkb_state_key_get_layout(state, keycode);
		if (active == XKB_LAYOUT_INVALID) {
			return {produced, {}};
		}
		return {produced, base_level(keymap, keycode, active),
			active != 0 ? base_level(keymap, keycode, 0) : std::span<const xkb_keysym_t>{}};
	}

	std::span<const xkb_keysym_t> produced() const { return produced_; }

	// Calls `test` with each symbol until it returns true: the produced
	// symbols first, then the base ones the key does not produce as well,
	// then the first layout's it has not reached yet. Whether `test`
	// returned true.
	template <typename Test>
	bool any(Test &&test) const {
		for (xkb_keysym_t sym : produced_) {
			if (test(sym)) {
				return true;
			}
		}
		for (xkb_keysym_t sym : base_) {
			if (!produces(sym) && test(sym)) {
				return true;
			}
		}
		for (xkb_keysym_t sym : first_) {
			if (!produces(sym) && !has(base_, sym) && test(sym)) {
				return true;
			}
		}
		return false;
	}

	// Calls `visit` with every symbol `any` would reach, in the same order.
	template <typename Visit>
	void each(Visit &&visit) const {
		any([&](xkb_keysym_t sym) {
			visit(sym);
			return false;
		});
	}

	// The symbol a chord recorded on this key names: a letter key on a
	// layout past the first records the first layout's letter, so the
	// chord reads `Super+T` whichever layout it was pressed on; every
	// other key the symbol it produces. 0 for a key that produces none.
	xkb_keysym_t recorded() const {
		for (xkb_keysym_t sym : first_) {
			xkb_keysym_t lower = xkb_keysym_to_lower(sym);
			if (lower >= XKB_KEY_a && lower <= XKB_KEY_z) {
				return lower;
			}
		}
		return produced_.empty() ? 0 : xkb_keysym_to_lower(produced_[0]);
	}

private:
	static std::span<const xkb_keysym_t> base_level(xkb_keymap *keymap, xkb_keycode_t keycode,
			xkb_layout_index_t layout) {
		const xkb_keysym_t *syms = nullptr;
		int count = xkb_keymap_key_get_syms_by_level(keymap, keycode, layout, 0, &syms);
		return {syms, static_cast<std::size_t>(count)};
	}

	static bool has(std::span<const xkb_keysym_t> syms, xkb_keysym_t sym) {
		for (xkb_keysym_t own : syms) {
			if (own == sym) {
				return true;
			}
		}
		return false;
	}

	bool produces(xkb_keysym_t sym) const { return has(produced_, sym); }

	std::span<const xkb_keysym_t> produced_;
	std::span<const xkb_keysym_t> base_;
	std::span<const xkb_keysym_t> first_;
};
