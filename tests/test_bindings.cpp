// Unit tests for the join of the settings registry to the actions behind it
// (src/input/bindings.cpp): every registry action has a runner, and the
// table an action's chords are put in follows from its scope and reach, never
// from its group label. Run via `meson test` (test 'bindings').

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <linux/input-event-codes.h>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <xkbcommon/xkbcommon.h>

#include "core/chord.h"
#include "core/settings.h"
#include "input/bindings.h"
#include "input/key_syms.h"
#include "input/shortcut_inhibit.h"

namespace {

int failures = 0;

void check(bool condition, const std::string &what) {
	if (!condition) {
		++failures;
		std::printf("FAIL %s\n", what.c_str());
	}
}

std::string named(const settings::ActionDef &def) {
	return std::string{def.scope == settings::Scope::global ? "[shortcuts] " : "[overview] "}
		+ std::string{def.name};
}

const settings::ActionDef &action(std::string_view name,
		settings::Scope scope = settings::Scope::global) {
	for (const settings::ActionDef &def : settings::registry()) {
		if (def.scope == scope && def.name == name) {
			return def;
		}
	}
	std::printf("FAIL the registry has no action '%s'\n", std::string{name}.c_str());
	std::exit(1);
}

// A key bound to a row with no runner would reach the client instead, so a
// row added to the registry without its runner fails here.
void every_action_has_a_runner() {
	for (const settings::ActionDef &def : settings::registry()) {
		check(Bindings::has_runner(def), named(def) + " has a runner");
	}
	settings::ActionDef orphan{settings::Scope::global, "no-such-action",
		"Nothing", "Nowhere", {}};
	check(!Bindings::has_runner(orphan), "an action nothing runs has no runner");
	orphan.scope = settings::Scope::overview;
	orphan.name = "go";
	check(Bindings::has_runner(orphan), "the overview's go has one");
	orphan.name = "launcher";
	check(!Bindings::has_runner(orphan),
		"a runner belongs to its own scope: the launcher is not an overview action");
}

// The capture actions are tried before all else, the launcher and the
// terminal reach the overview, the overview's own actions go in its table
// and every other action in the global one.
void tables_follow_scope_and_reach() {
	using Table = Bindings::Table;
	for (std::string_view name : {"shot-screen", "shot-screen-copy", "capture-pick",
			"capture-pick-copy", "capture-toolbar", "capture-toolbar-copy",
			"record-stop", "record-stop-copy", "volume-up", "volume-down", "volume-mute",
			"mic-mute", "brightness-up", "brightness-down", "media-play-pause", "media-next",
			"media-previous"}) {
		const settings::ActionDef &def = action(name);
		check(def.reach == settings::Reach::everywhere, std::string{name} + " reaches everywhere");
		check(Bindings::table_of(def) == Table::everywhere,
			std::string{name} + " is tried before all else");
	}
	for (std::string_view name : {"launcher", "terminal", "settings"}) {
		const settings::ActionDef &def = action(name);
		check(def.reach == settings::Reach::overview, std::string{name} + " reaches the overview");
		check(Bindings::table_of(def) == Table::global, std::string{name} + " is a global action");
	}
	check(Bindings::table_of(action("close")) == Table::global, "close is a global action");
	check(Bindings::table_of(action("go", settings::Scope::overview)) == Table::overview,
		"the overview's go is in the overview table");
	check(Bindings::table_of(action("hop-left", settings::Scope::overview)) == Table::overview,
		"the overview's hop-left is in the overview table");
	for (const settings::ActionDef &def : settings::registry()) {
		check(def.scope == settings::Scope::global || def.reach == settings::Reach::scope,
			named(def) + " is an overview action with a reach of its own");
	}
}

// The group is how the settings window names a section: renaming it changes
// the label and nothing about where the chords apply or what they run.
void renaming_the_group_changes_only_the_label() {
	for (const settings::ActionDef &def : settings::registry()) {
		settings::ActionDef renamed = def;
		renamed.group = "Renamed";
		check(renamed.group != def.group, named(def) + " has another label");
		check(Bindings::table_of(renamed) == Bindings::table_of(def),
			named(def) + " lands in the same table under another group");
		check(Bindings::has_runner(renamed) == Bindings::has_runner(def),
			named(def) + " keeps its runner under another group");
		check(renamed.reach == def.reach, named(def) + " keeps its reach under another group");
	}
}

// What the compositor sees of a key press on an xkbcommon-compiled keymap:
// the symbols the key produces and the binding modifiers held.
struct Pressed {
	std::vector<xkb_keysym_t> syms;
	uint32_t mods = 0;
};

// Holds the evdev keys `held` down on a keymap of `layout`, then presses
// `key`.
std::optional<Pressed> press(const char *layout, std::initializer_list<int> held, int key) {
	xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	xkb_rule_names names{.layout = layout};
	xkb_keymap *keymap = xkb_keymap_new_from_names(context, &names,
		XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (keymap == nullptr) {
		xkb_context_unref(context);
		return std::nullopt;
	}
	xkb_state *state = xkb_state_new(keymap);
	for (int code : held) {
		xkb_state_update_key(state, static_cast<xkb_keycode_t>(code + 8), XKB_KEY_DOWN);
	}
	Pressed out;
	const xkb_keysym_t *syms = nullptr;
	int count = xkb_state_key_get_syms(state, static_cast<xkb_keycode_t>(key + 8), &syms);
	out.syms.assign(syms, syms + count);
	auto active = [&](const char *name) {
		return xkb_state_mod_name_is_active(state, name, XKB_STATE_MODS_EFFECTIVE) > 0;
	};
	out.mods = (active(XKB_MOD_NAME_SHIFT) ? settings::mod_shift : 0)
		| (active(XKB_MOD_NAME_CTRL) ? settings::mod_ctrl : 0)
		| (active(XKB_MOD_NAME_ALT) ? settings::mod_alt : 0)
		| (active(XKB_MOD_NAME_LOGO) ? settings::mod_logo : 0);
	xkb_state_unref(state);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
	return out;
}

// The VT a press names, asked of every symbol it produces the way the
// compositor does; 0 for none.
int vt_of_press(const Pressed &pressed) {
	for (xkb_keysym_t sym : pressed.syms) {
		if (std::optional<int> vt = Bindings::vt_of(sym, pressed.mods)) {
			return *vt;
		}
	}
	return 0;
}

// Ctrl+Alt+F1 … F12 name VT 1 … 12 on the keymap the compositor builds: a
// standard `us` keymap gives that chord XF86Switch_VT_n, which has to switch
// as well as F_n does.
void vt_switching_matches_what_the_keymap_produces() {
	constexpr int function_keys[] = {KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7,
		KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12};
	for (int n = 1; n <= 12; n++) {
		std::string what = "Ctrl+Alt+F" + std::to_string(n);
		std::optional<Pressed> pressed = press("us", {KEY_LEFTCTRL, KEY_LEFTALT},
			function_keys[n - 1]);
		check(pressed.has_value(), "the us keymap compiles for " + what);
		if (!pressed.has_value()) {
			continue;
		}
		check(pressed->mods == (settings::mod_ctrl | settings::mod_alt),
			what + " holds Ctrl and Alt");
		check(pressed->syms.size() == 1
				&& pressed->syms[0] == XKB_KEY_XF86Switch_VT_1 + static_cast<unsigned>(n - 1),
			what + " produces XF86Switch_VT_" + std::to_string(n));
		check(vt_of_press(*pressed) == n, what + " names VT " + std::to_string(n));
		check(Bindings::vt_of(XKB_KEY_F1 + static_cast<unsigned>(n - 1), pressed->mods) == n,
			what + " names VT " + std::to_string(n) + " by its F key too");
	}
	check(Bindings::vt_of(XKB_KEY_XF86Switch_VT_1, 0) == 1
			&& Bindings::vt_of(XKB_KEY_XF86Switch_VT_12, 0) == 12,
		"the keysym that says Switch_VT names its VT whatever is held");
	check(!Bindings::vt_of(XKB_KEY_XF86Switch_VT_12 + 1, 0).has_value()
			&& !Bindings::vt_of(XKB_KEY_XF86Switch_VT_1 - 1, 0).has_value(),
		"the keysyms beside the twelve name no VT");
	check(!Bindings::vt_of(XKB_KEY_F13, settings::mod_ctrl | settings::mod_alt).has_value(),
		"Ctrl+Alt+F13 names no VT");

	// The F key alone names a VT only with exactly Ctrl+Alt held.
	for (std::initializer_list<int> held : {std::initializer_list<int>{},
			{KEY_LEFTCTRL}, {KEY_LEFTALT}, {KEY_LEFTSHIFT}, {KEY_LEFTMETA}}) {
		std::optional<Pressed> pressed = press("us", held, KEY_F1);
		check(pressed.has_value() && vt_of_press(*pressed) == 0,
			"F1 without both Ctrl and Alt names no VT");
	}
	for (uint32_t mods : {settings::mod_ctrl | settings::mod_alt | settings::mod_shift,
			settings::mod_ctrl | settings::mod_alt | settings::mod_logo,
			settings::mod_ctrl, settings::mod_alt, 0u}) {
		check(!Bindings::vt_of(XKB_KEY_F1, mods).has_value(),
			"F1 with a modifier set other than exactly Ctrl+Alt names no VT");
	}
}

// The way out of a window that holds every key is Escape with exactly Super.
void the_inhibit_way_out_is_super_escape_alone() {
	check(ShortcutInhibit::is_exit_chord(XKB_KEY_Escape, settings::mod_logo),
		"Super+Escape is the way out");
	for (uint32_t mods : {0u, settings::mod_logo | settings::mod_shift,
			settings::mod_logo | settings::mod_ctrl, settings::mod_logo | settings::mod_alt,
			settings::mod_ctrl, settings::mod_alt, settings::mod_shift}) {
		check(!ShortcutInhibit::is_exit_chord(XKB_KEY_Escape, mods),
			"Escape with any other modifier set is not");
	}
	check(!ShortcutInhibit::is_exit_chord(XKB_KEY_Tab, settings::mod_logo),
		"Super and another key is not");
}

} // namespace

// Shortcuts on a layout past the first: on `us,ru` switched to its second
// layout, the key T produces Cyrillic_ie, and the matcher still reaches the
// US layout's `t` after it, so Super+T works; the recorder reads a letter as
// the first layout's, whichever layout the chord was pressed on.
void shortcuts_match_the_first_layout() {
	xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	xkb_rule_names names{.layout = "us,ru"};
	xkb_keymap *keymap = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
	check(keymap != nullptr && xkb_keymap_num_layouts(keymap) == 2, "a us,ru keymap compiles");
	if (keymap == nullptr) {
		xkb_context_unref(context);
		return;
	}
	xkb_state *state = xkb_state_new(keymap);
	auto syms_of = [&](int key) {
		std::vector<xkb_keysym_t> reached;
		const xkb_keysym_t *produced = nullptr;
		xkb_keycode_t code = static_cast<xkb_keycode_t>(key + 8);
		int count = xkb_state_key_get_syms(state, code, &produced);
		KeySyms keys = KeySyms::of(state, keymap, code,
			{produced, static_cast<std::size_t>(count)});
		keys.each([&](xkb_keysym_t sym) { reached.push_back(sym); });
		return std::pair{reached, keys.recorded()};
	};

	auto [first_layout, first_recorded] = syms_of(KEY_T);
	check(first_layout == std::vector<xkb_keysym_t>{XKB_KEY_t} && first_recorded == XKB_KEY_t,
		"on the first layout T reaches t once");

	xkb_state_update_mask(state, 0, 0, 0, 0, 0, 1); // lock the second layout
	auto [second_layout, second_recorded] = syms_of(KEY_T);
	check(second_layout == std::vector<xkb_keysym_t>{XKB_KEY_Cyrillic_ie, XKB_KEY_Cyrillic_ie,
			XKB_KEY_t} || second_layout == std::vector<xkb_keysym_t>{XKB_KEY_Cyrillic_ie,
			XKB_KEY_t},
		"on the second layout T reaches its own symbol, then the first layout's t");
	check(!second_layout.empty() && second_layout.back() == XKB_KEY_t,
		"the first layout's symbol comes after the ones the key produces");
	check(second_recorded == XKB_KEY_t, "a letter is recorded as the first layout's");

	// Shift only changes what is produced: the base letter is still t.
	xkb_state_update_key(state, KEY_LEFTSHIFT + 8, XKB_KEY_DOWN);
	auto [shifted, shifted_recorded] = syms_of(KEY_T);
	check(!shifted.empty() && shifted.back() == XKB_KEY_t && shifted_recorded == XKB_KEY_t,
		"Shift+T on the second layout reaches t too");
	xkb_state_update_key(state, KEY_LEFTSHIFT + 8, XKB_KEY_UP);

	// A key that is no letter is recorded as what it produces.
	auto [enter, enter_recorded] = syms_of(KEY_ENTER);
	check(enter_recorded == XKB_KEY_Return, "Return is recorded as Return on any layout");
	auto [digit, digit_recorded] = syms_of(KEY_3);
	check(digit_recorded == XKB_KEY_3, "a digit is recorded as the digit");

	xkb_state_unref(state);
	xkb_keymap_unref(keymap);
	xkb_context_unref(context);
}

int main() {
	every_action_has_a_runner();
	tables_follow_scope_and_reach();
	vt_switching_matches_what_the_keymap_produces();
	the_inhibit_way_out_is_super_escape_alone();
	renaming_the_group_changes_only_the_label();
	shortcuts_match_the_first_layout();

	if (failures == 0) {
		std::printf("ALL PASSED\n");
		return 0;
	}
	std::printf("%d failure(s)\n", failures);
	return 1;
}
