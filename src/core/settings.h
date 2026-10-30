#pragma once

#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/chord.h"

namespace settings {

// The scope as the control socket and the settings window name it: `global`
// or `overview`.
std::string_view scope_name(Scope scope);
// The scope a name names; nullopt for any other text.
std::optional<Scope> parse_scope(std::string_view name);
// The file section that holds `scope`'s actions: `shortcuts` or `overview`.
std::string_view section_name(Scope scope);

// Where an action's chords are tried besides its scope's own table (the global
// one serves every view but the overview). `overview`: a global action the
// overview takes too (the launcher, the terminal); `everywhere`: tried before
// all else, so also in the overview and while a capture UI holds the keyboard.
enum class Reach { scope, overview, everywhere };

// What the `swipes` setting chose. GestureOptions (input/gesture.h) carries it
// into the gesture code. The order is the order of that setting's names.
enum class SwipePreset { three_finger_hops, four_finger_hops, off };

// What a login brings back, as the `restore` setting chose: the state the last
// session ended with, the session saved with Save now, or nothing. The order
// is the order of that setting's names.
enum class RestoreChoice { logout, saved, off };

// One action of the registry (docs/intents/input/config-file.md), in registry
// order. `group` and `label` are only how the settings window names it:
// where its chords apply is `reach`.
struct ActionDef {
	Scope scope;
	std::string_view name;
	std::string_view label;
	std::string_view group;
	std::vector<Chord> defaults;
	Reach reach = Reach::scope;
};

// Every action in registry order: the [shortcuts] ones first, the [overview]
// ones last with group "In the overview".
const std::vector<ActionDef> &registry();
// The action `name` of `scope`, or nullptr.
const ActionDef *find_action(std::string_view name, Scope scope);

// One bad line of canvas.conf, with its 1-based line number.
struct Error {
	int line = 0;
	std::string text;
};

// A `name = value` line of [shortcuts], [overview], [commands] or [actions]
// that parsed cleanly, with its 1-based line number. `name` is the action
// name, or the chord text ([commands] and [actions], where the chord names
// the line).
struct Entry {
	int line = 0;
	std::string name;
	std::vector<Chord> chords; // [shortcuts], [overview], [commands] and [actions]
	std::string value;         // [commands]: the command text; [actions]: the plugin action
	bool none = false;         // `= none`: the action has no keys
};

struct Command {
	Chord chord;
	std::string command;

	friend bool operator==(const Command &, const Command &) = default;
};

// One [actions] line: a chord that runs a plugin's action, named
// `<plugin id>/<action id>` as `action.run` names it.
struct PluginAction {
	Chord chord;
	std::string action;

	friend bool operator==(const PluginAction &, const PluginAction &) = default;
};

// Whether `text` can name a plugin action: `<plugin id>/<action id>`, both
// parts non-empty and no space in it. Whether a plugin declares it is the
// shell's to say.
bool is_plugin_action_name(std::string_view text);

// The effective settings: one key list per registry action (registry order),
// the commands and the plugin actions in file order, and one member per row
// of `fields` below. The constructor puts every setting at its default.
struct Resolved {
	Resolved();

	std::vector<std::vector<Chord>> keys;
	std::vector<Command> commands;
	std::vector<PluginAction> plugin_actions;
	SwipePreset swipes{};
	bool pinch_scale{};
	// The direction switches, each true when set the other way from its
	// default (input/gestures.md).
	bool mouse_traditional{};
	bool touchpad_traditional{};
	bool pan_traditional{};
	bool overview_down{};
	bool hops_away{};
	// [input] (input/keyboard-and-pointer.md). The keyboard names are xkbcommon's
	// rules, model, layout, variant and options; empty is its default.
	std::string keyboard_layout;
	std::string keyboard_variant;
	std::string keyboard_model;
	std::string keyboard_options;
	int repeat_rate{};  // per second; 0: no repeat
	int repeat_delay{}; // ms
	bool tap_to_click{};
	bool click_areas{}; // the click method: areas, else fingers
	bool disable_while_typing{};
	int mouse_speed{};    // libinput's accel speed times 100
	int touchpad_speed{};
	bool mouse_flat{};    // the acceleration profile: flat, else adaptive
	bool touchpad_flat{};
	bool left_handed{};
	RestoreChoice restore{};
	int lock_idle_minutes{}; // 0: no idle lock
	int screen_off_idle_minutes{}; // 0: the screens never turn off on idle
	bool night_light{};
	int night_light_k{};
	friend bool operator==(const Resolved &, const Resolved &) = default;
};

enum class Kind {
	choice,  // one of `names`
	toggle,  // `on` or `off`
	integer, // a whole number from `min` to `max`
	text,    // a line of text; empty is the default
};

// One setting of [gestures], [input] or [session]. `fields` is the one place
// its key, its settings.get/settings.set name, its allowed values, its
// default and the Resolved member that holds it are written; everything that
// parses, resolves, writes or lists settings reads it. Its value is an int: a
// choice's is the index of its name, a toggle's 0 or 1, an integer's itself;
// a text's is the text, `read_text` and `write_text`.
struct Field {
	std::string_view section; // "gestures", "input" or "session"
	std::string_view key;     // in the file
	std::string_view param;   // in settings.get and settings.set
	std::string_view help;    // what it does, in one line
	Kind kind;
	std::array<std::string_view, 3> names{}; // a choice's values, in index order
	std::string_view unit{};  // an integer: what it counts; a text: what it names
	int min = 0, max = 0;     // an integer: the lowest and highest number the file writes
	bool off = false;         // an integer: `off` is 0, and the only way the file writes it
	int fallback = 0;         // the value while the file does not say; a text's is empty
	std::variant<bool Resolved::*, int Resolved::*, SwipePreset Resolved::*,
		RestoreChoice Resolved::*, std::string Resolved::*> member;

	// A choice's names; a toggle's, off then on.
	std::span<const std::string_view> values() const {
		static constexpr std::array<std::string_view, 2> on_off = {"off", "on"};
		if (kind == Kind::toggle) {
			return on_off;
		}
		std::size_t count = 0;
		while (count < names.size() && !names[count].empty()) {
			count++;
		}
		return {names.data(), count};
	}
	// The number of every kind but text, whose `read` is 0.
	int read(const Resolved &resolved) const;
	void write(Resolved &resolved, int value) const;
	// A text's text; empty for every other kind.
	const std::string &read_text(const Resolved &resolved) const;
	void write_text(Resolved &resolved, std::string_view text) const;
};

// [gestures], then [input], then [session]; a section's rows are together, in
// the order the template and --help list them.
inline constexpr auto fields = std::to_array<Field>({
	{.section = "gestures", .key = "swipes", .param = "swipes",
		.help = "the fingers that hop between desktops, the other count opens the overview; "
			"off leaves 3 and 4 fingers to the clients",
		.kind = Kind::choice, .names = {"three-finger-hops", "four-finger-hops", "off"},
		.member = &Resolved::swipes},
	{.section = "gestures", .key = "pinch-scale", .param = "pinchScale",
		.help = "a Super + 2-finger pinch scales a desktop; off makes it a plain pinch",
		.kind = Kind::toggle, .fallback = 1, .member = &Resolved::pinch_scale},
	{.section = "gestures", .key = "mouse-scroll", .param = "mouseScroll",
		.help = "which way the mouse wheel scrolls apps",
		.kind = Kind::choice, .names = {"natural", "traditional"},
		.member = &Resolved::mouse_traditional},
	{.section = "gestures", .key = "touchpad-scroll", .param = "touchpadScroll",
		.help = "which way the touchpad scrolls apps",
		.kind = Kind::choice, .names = {"natural", "traditional"},
		.member = &Resolved::touchpad_traditional},
	{.section = "gestures", .key = "pan", .param = "pan",
		.help = "which way Super + scroll looks around",
		.kind = Kind::choice, .names = {"natural", "traditional"},
		.member = &Resolved::pan_traditional},
	{.section = "gestures", .key = "overview-swipe", .param = "overviewSwipe",
		.help = "the swipe that opens the overview",
		.kind = Kind::choice, .names = {"up", "down"}, .member = &Resolved::overview_down},
	{.section = "gestures", .key = "hop-swipe", .param = "hopSwipe",
		.help = "which way a swipe hops, toward the fingers or away from them",
		.kind = Kind::choice, .names = {"toward", "away"}, .member = &Resolved::hops_away},
	{.section = "input", .key = "keyboard-layout", .param = "keyboardLayout",
		.help = "the keyboard layouts, the first the one shortcuts are written on; "
			"empty is the system's default",
		.kind = Kind::text, .unit = "xkb layout names, comma separated, like us,ru",
		.member = &Resolved::keyboard_layout},
	{.section = "input", .key = "keyboard-variant", .param = "keyboardVariant",
		.help = "the variant of each layout, comma separated in the layouts' order",
		.kind = Kind::text, .unit = "xkb variant names, like dvorak",
		.member = &Resolved::keyboard_variant},
	{.section = "input", .key = "keyboard-model", .param = "keyboardModel",
		.help = "the keyboard model",
		.kind = Kind::text, .unit = "an xkb model name, like pc105",
		.member = &Resolved::keyboard_model},
	{.section = "input", .key = "keyboard-options", .param = "keyboardOptions",
		.help = "how layouts switch, what Caps Lock does and the like",
		.kind = Kind::text,
		.unit = "xkb options, comma separated, like grp:alt_shift_toggle,caps:escape",
		.member = &Resolved::keyboard_options},
	{.section = "input", .key = "repeat-rate", .param = "repeatRate",
		.help = "keys repeated per second while one is held; off stops the repeat",
		.kind = Kind::integer, .unit = "per second", .min = 1, .max = 200, .off = true,
		.fallback = 25, .member = &Resolved::repeat_rate},
	{.section = "input", .key = "repeat-delay", .param = "repeatDelay",
		.help = "how long a key is held before it repeats",
		.kind = Kind::integer, .unit = "ms", .min = 100, .max = 3000, .fallback = 600,
		.member = &Resolved::repeat_delay},
	{.section = "input", .key = "tap-to-click", .param = "tapToClick",
		.help = "a tap on the touchpad clicks: one finger left, two right, three middle",
		.kind = Kind::toggle, .fallback = 1, .member = &Resolved::tap_to_click},
	{.section = "input", .key = "touchpad-click", .param = "touchpadClick",
		.help = "what picks the button a press on the touchpad makes: the number of "
			"fingers on it, or the area of the pad pressed",
		.kind = Kind::choice, .names = {"fingers", "areas"},
		.member = &Resolved::click_areas},
	{.section = "input", .key = "disable-while-typing", .param = "disableWhileTyping",
		.help = "the touchpad ignores the hand while keys are typed",
		.kind = Kind::toggle, .fallback = 1, .member = &Resolved::disable_while_typing},
	{.section = "input", .key = "mouse-speed", .param = "mouseSpeed",
		.help = "the mouse's pointer speed, -100 the slowest, 100 the fastest, 0 its own",
		.kind = Kind::integer, .min = -100, .max = 100, .member = &Resolved::mouse_speed},
	{.section = "input", .key = "touchpad-speed", .param = "touchpadSpeed",
		.help = "the touchpad's pointer speed, -100 the slowest, 100 the fastest, 0 its own",
		.kind = Kind::integer, .min = -100, .max = 100, .member = &Resolved::touchpad_speed},
	{.section = "input", .key = "mouse-acceleration", .param = "mouseAcceleration",
		.help = "adaptive speeds the mouse pointer up as the mouse moves faster, "
			"flat keeps it one to one",
		.kind = Kind::choice, .names = {"adaptive", "flat"}, .member = &Resolved::mouse_flat},
	{.section = "input", .key = "touchpad-acceleration", .param = "touchpadAcceleration",
		.help = "adaptive speeds the touchpad pointer up as the fingers move faster, "
			"flat keeps it one to one",
		.kind = Kind::choice, .names = {"adaptive", "flat"},
		.member = &Resolved::touchpad_flat},
	{.section = "input", .key = "left-handed", .param = "leftHanded",
		.help = "swaps the left and right buttons of the mouse and the touchpad",
		.kind = Kind::toggle, .member = &Resolved::left_handed},
	{.section = "session", .key = "restore", .param = "restore",
		.help = "what a login brings back: what was open when the last session ended, "
			"the session saved with Save now, or nothing",
		.kind = Kind::choice, .names = {"logout", "saved", "off"},
		.member = &Resolved::restore},
	{.section = "session", .key = "lock-idle", .param = "lockIdleMinutes",
		.help = "minutes of idleness before the screen locks",
		.kind = Kind::integer, .unit = "minutes", .min = 1,
		// The idle timer takes milliseconds in an int.
		.max = std::numeric_limits<int>::max() / (60 * 1000), .off = true, .fallback = 5,
		.member = &Resolved::lock_idle_minutes},
	{.section = "session", .key = "screen-off-idle", .param = "screenOffIdleMinutes",
		.help = "minutes of idleness before the screens turn off",
		.kind = Kind::integer, .unit = "minutes", .min = 1,
		.max = std::numeric_limits<int>::max() / (60 * 1000), .off = true, .fallback = 10,
		.member = &Resolved::screen_off_idle_minutes},
	{.section = "session", .key = "night-light", .param = "nightLight",
		.help = "warm the screen",
		.kind = Kind::toggle, .member = &Resolved::night_light},
	{.section = "session", .key = "night-light-temperature", .param = "nightLightTemperature",
		.help = "the night light's colour temperature, warm at the low end",
		.kind = Kind::integer, .unit = "K", .min = 1000, .max = 6500, .fallback = 4000,
		.member = &Resolved::night_light_k},
});

// The row `param` names, checked while compiling.
consteval const Field &field(std::string_view param) {
	for (const Field &each : fields) {
		if (each.param == param) {
			return each;
		}
	}
	std::unreachable(); // a param no row has: not a constant expression
}
// The rows other code names.
inline constexpr const Field &lock_idle = field("lockIdleMinutes");
inline constexpr const Field &screen_off_idle = field("screenOffIdleMinutes");
inline constexpr const Field &night_light = field("nightLight");
inline constexpr const Field &night_light_temperature = field("nightLightTemperature");
inline constexpr const Field &keyboard_layout = field("keyboardLayout");
inline constexpr const Field &keyboard_variant = field("keyboardVariant");
inline constexpr const Field &keyboard_model = field("keyboardModel");
inline constexpr const Field &keyboard_options = field("keyboardOptions");

// The row of `key` in `section`, or nullptr.
const Field *find_field(std::string_view section, std::string_view key);
// The row `param` names, or nullptr.
const Field *find_param(std::string_view param);
// The value the file's `text` spells for `field`, or nullopt when it is not
// one the field allows. A text field has no number: `parse_text`.
std::optional<int> parse_value(const Field &field, std::string_view text);
// The text a text field takes `text` as, or nullopt when it holds a character
// no line of the file can carry; any other field takes none.
std::optional<std::string> parse_text(const Field &field, std::string_view text);
// The text the file writes the number `value` as; a text field has none.
std::string value_text(const Field &field, int value);
// The text the file writes for the field at its default: a text's is empty.
std::string default_text(const Field &field);
// A `name = value` line of the file; `name =` for an empty value.
std::string entry_line(std::string_view name, std::string_view value);
// Whether the settings may take `value`: a choice's index, a toggle's 0 or 1,
// an integer in its bounds, or 0 where the field has `off`. Never a text.
bool allows(const Field &field, long long value);
// The values the field takes, in a phrase: `three-finger-hops, four-finger-hops
// or off`, `1000 to 6500 K`, a text's own description.
std::string allowed(const Field &field);
// Every field with its values, default and help, section by section, for
// the --help text.
std::string fields_help();

// A `key = value` line of [gestures], [input] or [session] that parsed
// cleanly. `text` is a text field's value, `value` every other field's.
struct Setting {
	int line = 0;
	const Field *field = nullptr;
	int value = 0;
	std::string text;
};

// A parsed canvas.conf: the clean entries of each section in file order, and
// every bad line with its number. Bad lines are ignored; the rest applies.
struct Parsed {
	std::vector<Entry> shortcuts;
	std::vector<Entry> overview;
	std::vector<Entry> commands;
	std::vector<Entry> actions;
	std::vector<Setting> settings; // [gestures], [input] and [session]
	std::vector<Error> errors;
};

Parsed parse(std::string_view text);
// The line of the setting `field` has in force — the first the file gives —
// or 0 when the file has none.
int line_of(const Parsed &parsed, const Field &field);

// Resolution per scope: an action's keys are its line's when the file has one,
// else its defaults, but a chord the file gives to another action, command or
// plugin action is taken from any action that holds it only by default; a
// repeated chord on a later line of one scope is dropped by `parse`. A setting is its first
// line's, else its default.
Resolved resolve(const Parsed &parsed);

// The first-run file: a header comment, then every section with every action
// and every setting at its default, one line each, in registry order and
// the table's.
std::string template_text();

} // namespace settings
