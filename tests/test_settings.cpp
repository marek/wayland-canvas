// Unit tests for src/core/chord.cpp, settings.cpp and settings_file.cpp: chord
// parse, format and validate; canvas.conf parse with an error per bad line;
// resolution by the precedence rules; the first-run template; the in-place
// edits settings.set makes.
// Run via `meson test` (test 'settings').

#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "core/chord.h"
#include "core/settings.h"
#include "core/settings_file.h"

namespace {

using unit::check;

settings::Chord chord(std::string_view text,
	settings::Scope scope = settings::Scope::global) {
	auto parsed = settings::parse_chord(text, scope);
	check(parsed.has_value(),
		std::string{"chord '"} + std::string{text} + "' should parse");
	return parsed.value_or(settings::Chord{});
}

std::vector<settings::Chord> chords(std::initializer_list<std::string_view> texts,
	settings::Scope scope = settings::Scope::global) {
	std::vector<settings::Chord> out;
	for (std::string_view text : texts) {
		out.push_back(chord(text, scope));
	}
	return out;
}

// The resolved keys of `name` in `scope` as chord text.
std::vector<std::string> keys_of(const settings::Resolved &resolved,
		settings::Scope scope, std::string_view name) {
	std::size_t index = 0;
	for (const settings::ActionDef &def : settings::registry()) {
		if (def.scope == scope && def.name == name) {
			break;
		}
		index++;
	}
	std::vector<std::string> out;
	for (settings::Chord c : resolved.keys[index]) {
		out.push_back(settings::chord_text(c));
	}
	return out;
}

bool error_at(const settings::Parsed &parsed, int line, std::string_view text) {
	for (const settings::Error &error : parsed.errors) {
		if (error.line == line && error.text == text) {
			return true;
		}
	}
	return false;
}

bool error_on_line(const settings::Parsed &parsed, int line) {
	for (const settings::Error &error : parsed.errors) {
		if (error.line == line) {
			return true;
		}
	}
	return false;
}

void chords_parse_and_format() {
	// Global: every chord has Super, Ctrl or Alt, or a key that types nothing.
	for (std::string_view text : {
			"Super+Q", "Super+Return", "Super+Shift+M", "Ctrl+Alt+BackSpace",
			"Alt+F4", "Super+Ctrl+Shift+Left", "Super+Alt+Down", "Super+Space",
			"Shift+Print", "Ctrl+Shift+Print", "Alt+Print", "Print",
			"Super+Shift+3", "Super+0", "Super+Tab", "Super+W", "Super+F",
			"Super+Left", "Super+Up", "Super+M", "Super+T", "Super+Ctrl+D",
			"Super+Ctrl+F4", "Super+Shift+E", "Super+Shift+5", "Super+Shift+4",
			"Super+Ctrl+Shift+3", "F5", "Insert", "Pause", "Scroll_Lock",
			"XF86AudioPlay", "Super", "Super Super",
		}) {
		check(settings::parse_chord(text, settings::Scope::global).has_value(),
			std::string{"chord '"} + std::string{text} + "' parses globally");
		check(settings::chord_text(chord(text)) == text,
			std::string{"chord '"} + std::string{text} + "' round trips");
	}
	// The overview takes any chord, bare typing keys included.
	for (std::string_view text : {
			"BackSpace", "Delete", "Escape", "KP_Enter", "Plus", "Minus",
			"Equal", "Space", "3", "Return", "T", "Left",
		}) {
		check(settings::parse_chord(text, settings::Scope::overview).has_value(),
			std::string{"chord '"} + std::string{text} + "' parses in the overview");
		check(settings::chord_text(chord(text, settings::Scope::overview)) == text,
			std::string{"chord '"} + std::string{text} + "' round trips");
	}
}

void chords_case_insensitive() {
	check(settings::chord_text(chord("super+q")) == "Super+Q",
		"lower-case input parses and formats canonically");
	check(settings::chord_text(chord("SUPER+SHIFT+M")) == "Super+Shift+M",
		"upper-case input parses and formats canonically");
	check(settings::chord_text(chord("super+return")) == "Super+Return",
		"a key name parses case-insensitively");
	check(settings::chord_text(chord("backspace", settings::Scope::overview))
			== "BackSpace",
		"a multi-word key name parses case-insensitively");
	check(settings::chord_text(chord("kp_enter", settings::Scope::overview))
			== "KP_Enter",
		"KP_Enter round trips");
	check(settings::chord_text(chord("print")) == "Print", "Print round trips");
	check(settings::chord_text(chord("f4")) == "F4", "F4 round trips");
	check(settings::chord_text(chord("3", settings::Scope::overview)) == "3",
		"a digit key round trips");
}

void canonical_modifier_order() {
	check(settings::chord_text(chord("shift+ctrl+super+q")) == "Super+Ctrl+Shift+Q",
		"modifiers are written Super, Ctrl, Alt, Shift, whatever the input order");
	check(settings::chord_text(chord("alt+shift+q")) == "Alt+Shift+Q",
		"two modifiers sort canonically too");
	check(settings::chord_text(chord("SHIFT+ALT+q")) == "Alt+Shift+Q",
		"canonical order holds for mixed case");
}

void the_super_tap() {
	settings::Chord tap = chord("Super");
	check(tap.tap(), "a lone Super parses as the tap");
	check(settings::chord_text(tap) == "Super", "the tap formats as `Super`");
	check(settings::parse_chord("super", settings::Scope::overview).has_value()
			&& settings::parse_chord("super", settings::Scope::global).has_value(),
		"the tap parses in both scopes");
	check(!settings::parse_chord("Ctrl", settings::Scope::global).has_value(),
		"a lone Ctrl is an error");
	check(!settings::parse_chord("Ctrl", settings::Scope::overview).has_value(),
		"a lone Ctrl is an error in the overview too");
	check(!settings::parse_chord("Super+Ctrl", settings::Scope::overview).has_value(),
		"a modifier as the key of a chord is an error");
}

void the_super_double_tap() {
	settings::Chord twice = chord("Super Super");
	check(twice.tap() && twice.twice, "two Supers parse as the double tap");
	check(twice != chord("Super"), "the double tap is not the lone tap");
	check(settings::chord_text(chord("super  SUPER")) == "Super Super",
		"the double tap reads in any case and spacing, written `Super Super`");
	check(settings::parse_chord("Super Super", settings::Scope::overview).has_value(),
		"the double tap parses in the overview too");
	check(!settings::parse_chord("Super Super Super", settings::Scope::global).has_value()
			&& !settings::parse_chord("Super Ctrl", settings::Scope::global).has_value()
			&& !settings::parse_chord("Super Super+K", settings::Scope::global).has_value(),
		"only two Supers make the double tap");
	settings::Resolved taken = settings::resolve(settings::parse(
		"[shortcuts]\nlauncher = Super Super\n"));
	check(keys_of(taken, settings::Scope::global, "launcher")
				== std::vector<std::string>{"Super Super"}
			&& keys_of(taken, settings::Scope::global, "pan-back").empty(),
		"a file giving the double tap to another action takes it from pan-back");
	settings::Resolved apart = settings::resolve(settings::parse(
		"[shortcuts]\nlauncher = Super\n"));
	check(keys_of(apart, settings::Scope::global, "launcher")
				== std::vector<std::string>{"Super"}
			&& keys_of(apart, settings::Scope::global, "pan-back")
				== std::vector<std::string>{"Super Super"},
		"the lone tap and the double tap are held apart");
}

void validation_per_scope() {
	auto global_error = [](std::string_view text) {
		auto parsed = settings::parse_chord(text, settings::Scope::global);
		return parsed.has_value() ? std::string{} : parsed.error();
	};
	check(global_error("A") == "A needs Super, Ctrl or Alt",
		"a bare typing key is rejected with the reason");
	check(global_error("Shift+A") == "A needs Super, Ctrl or Alt",
		"Shift alone does not make a chord valid");
	check(global_error("x") == "X needs Super, Ctrl or Alt",
		"a lower-case key is named by its upper-case form");
	check(global_error("Foo?").starts_with("unknown key"),
		"an unknown key is an error");
	check(settings::parse_chord("F5", settings::Scope::global).has_value(),
		"a function key needs no modifier");
	check(settings::parse_chord("Print", settings::Scope::global).has_value(),
		"Print types no character");
	check(settings::parse_chord("XF86Terminal", settings::Scope::global).has_value(),
		"an XF86 key types no character");
	check(settings::parse_chord("Super+X", settings::Scope::global).has_value(),
		"Super makes any key valid");
	check(settings::parse_chord("A", settings::Scope::overview).has_value(),
		"the overview scope takes any chord");
	check(settings::parse_chord("Left", settings::Scope::overview).has_value(),
		"a bare arrow is valid in the overview");
}

void registry_defaults() {
	check(keys_of(settings::resolve(settings::parse("")), settings::Scope::global, "launcher")
			== std::vector<std::string>{"Super+Space"},
		"an empty file resolves to the launcher's default");
	check(keys_of(settings::resolve(settings::parse("")), settings::Scope::global, "close")
			== std::vector<std::string>({"Super+Q", "Alt+F4"}),
		"close holds two default chords");
	check(keys_of(settings::resolve(settings::parse("")), settings::Scope::overview, "zoom-in")
			== std::vector<std::string>({"Plus", "Equal"}),
		"the overview's zoom-in defaults parse");
	check(keys_of(settings::resolve(settings::parse("")), settings::Scope::overview, "leave")
			== std::vector<std::string>({"Super+Tab", "Super+W"}),
		"leaving the overview has its own chords");
	const settings::ActionDef *tap_holder = nullptr;
	for (const settings::ActionDef &def : settings::registry()) {
		for (settings::Chord c : def.defaults) {
			bool lone = c.tap() && !c.twice;
			check(!lone, std::string{"no default is the lone tap ("}
				+ std::string{def.name} + ")");
			if (lone) {
				tap_holder = &def;
			}
		}
	}
	check(tap_holder == nullptr, "the lone Super tap is no action's default");
	check(keys_of(settings::resolve(settings::parse("")), settings::Scope::global, "pan-back")
			== std::vector<std::string>{"Super Super"},
		"the double tap goes back from a look away by default");
	settings::Resolved fresh = settings::resolve(settings::parse(""));
	check(keys_of(fresh, settings::Scope::global, "window-switcher")
			== std::vector<std::string>{"Alt+Tab"}, "Alt+Tab switches windows");
	check(keys_of(fresh, settings::Scope::global, "window-switcher-back")
			== std::vector<std::string>{"Alt+Shift+Tab"}, "Alt+Shift+Tab switches backwards");
	for (const char *name : {"focus-left", "focus-right", "focus-up", "focus-down"}) {
		check(keys_of(fresh, settings::Scope::global, name).empty(),
			std::string{name} + " has no default chord");
	}
}

void precedence_file_beats_default() {
	settings::Resolved resolved =
		settings::resolve(settings::parse("[shortcuts]\nlauncher = Super+K\n"));
	check(keys_of(resolved, settings::Scope::global, "launcher") == std::vector<std::string>{"Super+K"},
		"a file line replaces an action's keys wholly");
	check(keys_of(resolved, settings::Scope::global, "terminal") == std::vector<std::string>{"Super+Return"},
		"an untouched action keeps its defaults");
}

void precedence_first_line_wins() {
	settings::Parsed parsed = settings::parse(
		"[shortcuts]\nterminal = Super+Return, Super+T\ntiling = Super+T\n");
	check(parsed.errors.size() == 1 && parsed.errors[0].line == 3,
		"a chord on a later line of the scope is an error on that line");
	check(keys_of(settings::resolve(parsed), settings::Scope::global, "terminal")
			== std::vector<std::string>({"Super+Return", "Super+T"}),
		"the first line keeps the chord");
	check(keys_of(settings::resolve(parsed), settings::Scope::global, "tiling").empty(),
		"the later line loses the chord (the rest of that line stands)");
}

void precedence_none() {
	settings::Resolved resolved =
		settings::resolve(settings::parse("[shortcuts]\nlauncher = none\n"));
	check(keys_of(resolved, settings::Scope::global, "launcher").empty(), "`none` leaves the action keyless");
	check(keys_of(resolved, settings::Scope::global, "terminal") == std::vector<std::string>{"Super+Return"},
		"`none` touches only its own action");
}

void precedence_taken_from_default_holders() {
	settings::Resolved resolved = settings::resolve(settings::parse(
		"[commands]\nSuper+Space = firefox\n"));
	check(keys_of(resolved, settings::Scope::global, "launcher").empty(),
		"a chord given to a command is taken from the action holding it by default");
	check(resolved.commands.size() == 1
			&& settings::chord_text(resolved.commands[0].chord) == "Super+Space"
			&& resolved.commands[0].command == "firefox",
		"the command itself stands");
	check(keys_of(resolved, settings::Scope::global, "terminal") == std::vector<std::string>{"Super+Return"},
		"other defaults are untouched");
}

void errors_carry_line_numbers() {
	settings::Parsed parsed = settings::parse(
		"# a comment line\n"
		"launcher = Super+Q\n"
		"[shortcuts]\n"
		"lancher = Super+P\n"
		"terminal = Supr+T\n"
		"[whatever]\n"
		"x = y\n"
		"[gestures]\n"
		"swipes = sometimes\n"
		"pinch-scale = maybe\n"
		"waggle = on\n");
	check(error_at(parsed, 2, "a line before any section"),
		"a line before any section is an error with its number");
	check(error_at(parsed, 4, "unknown action 'lancher'"),
		"an unknown action is an error with its number");
	check(error_on_line(parsed, 5), "a bad chord is an error with its number");
	check(error_at(parsed, 6, "unknown section 'whatever'"),
		"an unknown section is an error with its number");
	check(!error_on_line(parsed, 7),
		"an unknown section's lines are ignored, not errors");
	check(error_on_line(parsed, 9) && error_on_line(parsed, 10) && error_on_line(parsed, 11),
		"bad gesture values are errors with their numbers");
	// Everything else still applies.
	check(keys_of(settings::resolve(parsed), settings::Scope::global, "launcher")
			== std::vector<std::string>{"Super+Space"},
		"the good lines apply around the errors");
}

// The values a field takes at its edges, for the checks that run over the
// whole table: every name of a choice or toggle, an integer's bounds and
// default, and 0 where the field has `off`.
std::vector<int> edge_values(const settings::Field &field) {
	std::vector<int> out;
	switch (field.kind) {
	case settings::Kind::choice:
	case settings::Kind::toggle:
		for (std::size_t i = 0; i < field.values().size(); i++) {
			out.push_back(static_cast<int>(i));
		}
		break;
	case settings::Kind::integer:
		out = {field.min, field.max, field.fallback};
		if (field.off) {
			out.push_back(0);
		}
		break;
	case settings::Kind::text:
		break; // not a number: the text tests
	}
	return out;
}

// A value of `field` as one line of its section.
std::string setting_text(const settings::Field &field, int value) {
	return std::format("[{}]\n{} = {}\n", field.section, field.key,
		settings::value_text(field, value));
}

// The settings table (settings.h): its rows are well-formed.
void the_table_is_well_formed() {
	for (std::size_t i = 0; i < settings::fields.size(); i++) {
		const settings::Field &field = settings::fields[i];
		std::string name{field.key};
		check(settings::find_field(field.section, field.key) == &field,
			name + " is found by its section and key");
		check(settings::find_param(field.param) == &field,
			name + " is found by its param");
		if (field.kind != settings::Kind::text) {
			check(settings::allows(field, field.fallback), name + " allows its own default");
		}
		check(!field.help.empty(), name + " says what it does");
		check(field.section == "gestures" || field.section == "input"
				|| field.section == "session",
			name + " is in [gestures], [input] or [session]");
		if (field.kind == settings::Kind::choice) {
			check(field.values().size() >= 2, name + " has at least two names");
		}
		if (field.kind == settings::Kind::integer) {
			check(field.min <= field.max, name + " has bounds");
		}
		if (field.kind == settings::Kind::text) {
			check(!field.unit.empty() && field.fallback == 0,
				name + " says what text it takes and has no number");
		}
		for (std::size_t j = 0; j < i; j++) {
			check(settings::fields[j].param != field.param
					&& (settings::fields[j].section != field.section
						|| settings::fields[j].key != field.key),
				name + " shares neither its key nor its param with another row");
		}
	}
	settings::Resolved defaults;
	for (const settings::Field &field : settings::fields) {
		check(field.read(defaults) == field.fallback,
			std::format("{} starts at its default", field.key));
	}
}

// Every value of every setting is written by the file, parsed back and
// resolved to itself, and changes no other setting.
void every_setting_round_trips() {
	settings::Resolved defaults;
	for (const settings::Field &field : settings::fields) {
		for (int value : edge_values(field)) {
			std::string what = std::format("{} = {}", field.key,
				settings::value_text(field, value));
			settings::Parsed parsed = settings::parse(setting_text(field, value));
			check(parsed.errors.empty(), what + " parses");
			settings::Resolved resolved = settings::resolve(parsed);
			check(field.read(resolved) == value, what + " resolves to itself");
			for (const settings::Field &other : settings::fields) {
				check(&other == &field || other.read(resolved) == other.fallback,
					what + " leaves " + std::string{other.key} + " alone");
			}
		}
	}
}

// A value outside what a field takes is an error naming what it takes, on
// its line, and the default stays.
void bad_values_are_errors() {
	for (const settings::Field &field : settings::fields) {
		std::vector<std::string> bad = {"sideways", "1.5"};
		if (field.kind == settings::Kind::integer) {
			bad = {"sometimes", std::to_string(field.min - 1),
				std::to_string(static_cast<long long>(field.max) + 1),
				"4294967301"};
			if (field.min > -3) {
				bad.push_back("-3");
			}
			if (field.off) {
				bad.push_back("0");
			}
		} else if (field.kind == settings::Kind::text) {
			continue; // any line of text is a text: the text tests
		}
		for (const std::string &value : bad) {
			std::string what = std::format("{} = '{}'", field.key, value);
			settings::Parsed parsed = settings::parse(
				std::format("[{}]\n{} = {}\n", field.section, field.key, value));
			check(error_at(parsed, 2, std::format("{} must be {}", field.key,
					settings::allowed(field))),
				what + " is an error naming what the setting takes");
			check(field.read(settings::resolve(parsed)) == field.fallback,
				what + " leaves the default");
		}
	}
	check(settings::allowed(*settings::find_param("hopSwipe")) == "toward or away",
		"a choice names its values");
	check(settings::resolve(settings::parse("")).restore == settings::RestoreChoice::logout,
		"a login brings back what the last session ended with unless told otherwise");
	for (auto [name, choice] : {
			std::pair{"logout", settings::RestoreChoice::logout},
			std::pair{"saved", settings::RestoreChoice::saved},
			std::pair{"off", settings::RestoreChoice::off}}) {
		settings::Resolved resolved = settings::resolve(
			settings::parse(std::format("[session]\nrestore = {}\n", name)));
		check(resolved.restore == choice, std::format("restore = {} is read", name));
	}
	check(!error_on_line(settings::parse("[session]\nlock-idle = off\n"), 2),
		"lock-idle = off is accepted");
	check(!error_on_line(settings::parse(std::format("[session]\nlock-idle = {}\n",
			settings::lock_idle.max)), 2),
		"the largest idle time the timer holds is accepted");
	check(error_at(settings::parse("[gestures]\nwaggle = on\n"), 2,
			"unknown setting 'waggle'"),
		"a key no row has is an unknown setting");
}

// The first setting line wins, a later one is ignored.
void first_line_of_a_setting_wins() {
	settings::Resolved resolved = settings::resolve(settings::parse(
		"[gestures]\npan = traditional\npan = natural\n"));
	check(resolved.pan_traditional, "the first pan line wins");
}

// The first-run file and --help are written from the table.
void template_and_help_list_every_setting() {
	std::string text = settings::template_text();
	settings::Parsed parsed = settings::parse(text);
	check(parsed.errors.empty(), "the template parses without errors");
	check(settings::resolve(parsed) == settings::resolve(settings::parse("")),
		"the template resolves to exactly the defaults");
	check(text.find("[commands]\n") != std::string::npos
			&& text.find("# Super+B = firefox") != std::string::npos,
		"the template holds an empty [commands] with a commented example");
	check(text.find("[gestures]\n") != std::string::npos
			&& text.find("[session]\n") != std::string::npos,
		"the template holds [gestures] and [session]");
	std::string help = settings::fields_help();
	for (const settings::Field &field : settings::fields) {
		std::string key{field.key};
		check(text.find("\n" + settings::entry_line(field.key,
				settings::default_text(field)) + "\n") != std::string::npos,
			key + " is written in the template at its default");
		check(text.find(std::string{field.help}) != std::string::npos,
			key + " is explained in the template");
		check(help.find(std::format("{} = {}", field.key, settings::allowed(field)))
				!= std::string::npos && help.find(std::string{field.help})
					!= std::string::npos,
			key + " is in --help with what it takes");
	}
	check(text.find("# Apps\n") != std::string::npos
			&& text.find("# Windows\n") != std::string::npos
			&& text.find("# In the overview\n") != std::string::npos,
		"the template names the groups");
}

// File::set writes every setting in place.
void set_writes_every_setting() {
	for (const settings::Field &field : settings::fields) {
		for (int value : edge_values(field)) {
			settings::File file{"# kept\n"};
			auto edit = file.set(field, value);
			std::string what = std::format("set {} = {}", field.key,
				settings::value_text(field, value));
			check(edit.has_value(), what + " succeeds");
			settings::File reloaded{edit->text};
			check(reloaded.parsed().errors.empty()
					&& field.read(reloaded.resolved()) == value
					&& edit->text.starts_with("# kept\n"),
				what + " is written, resolves to itself, and keeps the comment");
		}
		long long past = static_cast<long long>(field.max) + 1;
		settings::File file{"[gestures]\n"};
		check(!file.set(field, field.kind == settings::Kind::integer ? past
				: static_cast<long long>(field.values().size())).has_value(),
			std::format("set {} past its values is an error", field.key));
		if (field.kind == settings::Kind::integer) {
			check(!file.set(field, static_cast<long long>(field.max) * 100000).has_value(),
				std::format("set {} past an int is an error, not a wrapped value",
					field.key));
		}
	}
	settings::File file{"[gestures]\npan = natural\npan = natural\n"};
	auto edit = file.set(*settings::find_param("pan"), 1);
	check(edit.has_value() && edit->text == "[gestures]\npan = traditional\n",
		"set rewrites the first line and drops the duplicate");
	check(!file.set(*settings::find_param("pan"), 2).has_value(),
		"a way that is neither is an error");
	settings::File untouched{"[gestures]\npan = natural\npan = natural\n"};
	check(!untouched.set(*settings::find_param("pan"), 2).has_value()
			&& untouched.text() == "[gestures]\npan = natural\npan = natural\n",
		"an error leaves the file as it was");
}

void edit_keeps_every_other_byte() {
	std::string before =
		"# the header\n"
		"\n"
		"[shortcuts]\n"
		"# Apps first\n"
		"launcher=Super+Space\n"
		"terminal =   Super+Return\n"
		"\n"
		"[commands]\n"
		"# keep me\n"
		"Super+B = firefox # a comment after the value\n";
	settings::File file{before};
	auto edit = file.set_action(settings::Scope::global, "launcher",
		std::optional{chords({"Super+K"})});
	check(edit.has_value(), "set_action on an existing line succeeds");
	std::string after = edit->text;
	// Line by line: only the launcher line may differ.
	std::vector<std::string> before_lines, after_lines;
	for (std::size_t i = 0, start = 0; i <= before.size(); i++) {
		if (i == before.size() || before[i] == '\n') {
			before_lines.push_back(before.substr(start, i - start));
			start = i + 1;
		}
	}
	for (std::size_t i = 0, start = 0; i <= after.size(); i++) {
		if (i == after.size() || after[i] == '\n') {
			after_lines.push_back(after.substr(start, i - start));
			start = i + 1;
		}
	}
	check(before_lines.size() == after_lines.size(),
		"the edit changed no line count");
	if (before_lines.size() == after_lines.size()) {
		int changed = 0;
		for (std::size_t i = 0; i < before_lines.size(); i++) {
			if (before_lines[i] != after_lines[i]) {
				changed++;
				check(after_lines[i] == "launcher = Super+K",
					"the one changed line is the rewritten entry");
			}
		}
		check(changed == 1, "exactly one line changed");
	}
	// And the new file parses to what was set.
	settings::File reloaded{after};
	check(keys_of(reloaded.resolved(), settings::Scope::global, "launcher")
			== std::vector<std::string>{"Super+K"},
		"the edited file resolves to the new keys");
	check(keys_of(reloaded.resolved(), settings::Scope::global, "terminal")
			== std::vector<std::string>{"Super+Return"},
		"the odd spacing of an untouched line still parses");
	check(reloaded.parsed().commands.size() == 1
			&& reloaded.parsed().commands[0].value
				== "firefox # a comment after the value",
		"'#' inside a value is literal");
}

void edit_appends_into_missing_section() {
	std::string before = "[shortcuts]\nlauncher = Super+Space\n";
	settings::File file{before};
	auto edit = file.set(*settings::find_param("swipes"),
		static_cast<long long>(settings::SwipePreset::four_finger_hops));
	check(edit.has_value(), "set succeeds");
	check(edit->text == "[shortcuts]\nlauncher = Super+Space\n"
			"\n[gestures]\nswipes = four-finger-hops\n",
		"a missing section is appended at the end of the file");
	settings::File reloaded{edit->text};
	check(reloaded.resolved().swipes == settings::SwipePreset::four_finger_hops,
		"the appended value resolves");

	settings::File no_overview{"[shortcuts]\nlauncher = none\n"};
	auto overview_edit = no_overview.set_action(settings::Scope::overview, "go",
		std::optional{chords({"Return"}, settings::Scope::overview)});
	check(overview_edit.has_value()
			&& overview_edit->text.find("[overview]\ngo = Return\n")
				!= std::string::npos,
		"a missing [overview] section is appended too");
}

void edit_reports_moved() {
	// From a file without the launcher's line: taking Super+Space for the
	// terminal moves it off the launcher, which holds it only by default
	// (no line rewritten).
	settings::File file{"[shortcuts]\nterminal = Super+Return\n"};
	auto edit = file.set_action(settings::Scope::global, "terminal",
		std::optional{chords({"Super+Space"})});
	check(edit.has_value() && edit->moved.size() == 1
			&& edit->moved[0].action == "launcher"
			&& settings::chord_text(edit->moved[0].keys[0]) == "Super+Space",
		"a chord taken from a default holder is reported moved");
	check(edit->text == "[shortcuts]\nterminal = Super+Space\n",
		"a default holder has no line to rewrite");

	// From a file line: the loser's line is rewritten without the chord.
	std::string with_lines =
		"[shortcuts]\nlauncher = Super+Space, Super+L\nterminal = Super+Return\n";
	settings::File lined{with_lines};
	auto lined_edit = lined.set_action(settings::Scope::global, "terminal",
		std::optional{chords({"Super+Space"})});
	check(lined_edit.has_value() && lined_edit->moved.size() == 1
			&& lined_edit->moved[0].action == "launcher",
		"the loser action is reported");
	check(lined_edit->text ==
			"[shortcuts]\nlauncher = Super+L\nterminal = Super+Space\n",
		"the loser's line keeps its other chords, the winner's is replaced");

	// A command losing its chord: its line goes.
	std::string with_command =
		"[shortcuts]\nlauncher = Super+Space\n\n[commands]\nSuper+K = foot\n";
	settings::File commanded{with_command};
	auto commanded_edit = commanded.set_action(settings::Scope::global, "terminal",
		std::optional{chords({"Super+K"})});
	check(commanded_edit.has_value() && commanded_edit->moved.size() == 1
			&& commanded_edit->moved[0].action.empty()
			&& commanded_edit->moved[0].command == "foot",
		"a losing command is reported with its command text");
	check(commanded_edit->text ==
			"[shortcuts]\nlauncher = Super+Space\nterminal = Super+K\n"
			"\n[commands]\n",
		"the losing command's line is removed");

	// set_commands takes from an action with a file line.
	settings::File both{
		"[shortcuts]\nterminal = Super+Return\n\n[commands]\n"};
	auto commands_edit = both.set_commands(
		{{chord("Super+Return"), "foot"}});
	check(commands_edit.has_value() && commands_edit->moved.size() == 1
			&& commands_edit->moved[0].action == "terminal",
		"a command taking an action's chord reports the action");
	check(commands_edit->text == "[shortcuts]\n\n[commands]\nSuper+Return = foot\n",
		"the action's emptied line went, the command was written");
}

void edit_back_to_defaults() {
	std::string before = "[shortcuts]\nlauncher = Super+K\n";
	settings::File file{before};
	auto edit = file.set_action(settings::Scope::global, "launcher", {});
	check(edit.has_value()
			&& edit->text == "[shortcuts]\nlauncher = Super+Space\n",
		"a null keys list writes the action's defaults into its line");
	settings::File reloaded{edit->text};
	check(keys_of(reloaded.resolved(), settings::Scope::global, "launcher")
			== std::vector<std::string>{"Super+Space"},
		"the written defaults resolve as the defaults");
}

void edit_errors() {
	settings::File file{settings::template_text()};
	auto unknown = file.set_action(settings::Scope::global, "lancher",
		std::optional{chords({"Super+K"})});
	check(!unknown.has_value() && unknown.error() == "unknown action 'lancher'",
		"an unknown action is an error");
	auto bad_scope = file.set_action(settings::Scope::overview, "launcher",
		std::optional{chords({"Super+K"})});
	check(!bad_scope.has_value(),
		"a global action is unknown in the overview scope");
	auto dup = file.set_action(settings::Scope::global, "launcher",
		std::optional{chords({"Super+K", "Super+K"})});
	check(!dup.has_value() && dup.error() == "chord 'Super+K' given twice",
		"a chord twice in the new keys is an error");
	auto dup_commands = file.set_commands(
		{{chord("Super+B"), "firefox"}, {chord("Super+B"), "foot"}});
	check(!dup_commands.has_value(),
		"a chord twice in the new commands is an error");
}

void overview_resolution() {
	settings::Resolved resolved = settings::resolve(settings::parse(
		"[overview]\ngo = KP_Enter\ntiling = none\n"));
	check(keys_of(resolved, settings::Scope::overview, "go") == std::vector<std::string>{"KP_Enter"},
		"an overview line replaces that action's overview keys");
	check(keys_of(resolved, settings::Scope::overview, "tiling").empty(),
		"`none` works in the overview too");
	check(keys_of(resolved, settings::Scope::overview, "back") == std::vector<std::string>{"Escape"},
		"untouched overview actions keep their defaults");
	check(keys_of(resolved, settings::Scope::global, "launcher") == std::vector<std::string>{"Super+Space"},
		"overview lines leave global actions alone");
}

// [actions]: a chord that runs a plugin's action.
void actions_parse_and_resolve() {
	settings::Parsed parsed = settings::parse(
		"[actions]\n"
		"Super+Shift+M = canvas.audio/volume-mute\n"
		"Ctrl+Alt+B = canvas.brightness/brightness-up\n");
	check(parsed.errors.empty(), "an [actions] section parses clean");
	settings::Resolved resolved = settings::resolve(parsed);
	check(resolved.plugin_actions.size() == 2
			&& settings::chord_text(resolved.plugin_actions[0].chord) == "Super+Shift+M"
			&& resolved.plugin_actions[0].action == "canvas.audio/volume-mute"
			&& settings::chord_text(resolved.plugin_actions[1].chord) == "Ctrl+Alt+B"
			&& resolved.plugin_actions[1].action == "canvas.brightness/brightness-up",
		"the actions resolve in file order with their chords");
	check(settings::resolve(settings::parse("")).plugin_actions.empty(),
		"a file with no [actions] binds nothing");

	settings::Parsed padded = settings::parse("[actions]\n  Super+Y   =   canvas.x/y  \n");
	check(padded.errors.empty() && padded.actions.size() == 1
			&& padded.actions[0].value == "canvas.x/y",
		"spaces round the chord and the action are trimmed");
}

void actions_bad_lines() {
	settings::Parsed parsed = settings::parse(
		"[actions]\n"
		"Super+Shift+M = canvas.audio/volume-mute\n"
		"Super+Nope+K = canvas.x/y\n"
		"Super+K = nothing\n"
		"Super+L = a/b/c\n"
		"Super+J = /b\n"
		"Super+H = a/\n"
		"Super+G = two words/here\n"
		"K = canvas.x/y\n");
	check(error_on_line(parsed, 3), "a chord that does not parse is an error on its line");
	check(error_at(parsed, 4,
			"'nothing' is not a plugin action: write <plugin id>/<action id>"),
		"a value without a slash is not a plugin action");
	check(error_on_line(parsed, 5) && error_on_line(parsed, 6) && error_on_line(parsed, 7)
			&& error_on_line(parsed, 8),
		"a name with two slashes, an empty side or a space is not a plugin action");
	check(error_on_line(parsed, 9), "the global chord rules apply: a bare key needs a modifier");
	check(parsed.actions.size() == 1 && parsed.actions[0].name == "Super+Shift+M",
		"the good line stands among the bad ones");
	check(settings::is_plugin_action_name("canvas.audio/volume-up")
			&& !settings::is_plugin_action_name("canvas.audio")
			&& !settings::is_plugin_action_name("/")
			&& !settings::is_plugin_action_name(""),
		"is_plugin_action_name wants <plugin id>/<action id>");
}

void actions_share_the_chord_table() {
	// One chord, three lines of one scope: the first line keeps it.
	settings::Parsed parsed = settings::parse(
		"[shortcuts]\nterminal = Super+T\n"
		"[commands]\nSuper+T = foot\nSuper+U = foot\n"
		"[actions]\nSuper+U = canvas.x/y\nSuper+V = canvas.x/y\n");
	check(error_at(parsed, 4, "chord 'Super+T' is already bound on line 2"),
		"a command may not take a chord an earlier action line holds");
	check(error_at(parsed, 7, "chord 'Super+U' is already bound on line 5"),
		"a plugin action may not take a chord an earlier command line holds");
	settings::Resolved resolved = settings::resolve(parsed);
	check(resolved.plugin_actions.size() == 1
			&& settings::chord_text(resolved.plugin_actions[0].chord) == "Super+V",
		"the plugin action that lost its only chord is not bound");

	// A chord given to a plugin action is taken from the action holding it
	// only by default.
	settings::Resolved taken = settings::resolve(settings::parse(
		"[actions]\nSuper+Space = canvas.x/y\n"));
	check(keys_of(taken, settings::Scope::global, "launcher").empty(),
		"a chord given to a plugin action is taken from an action holding it by default");
	check(keys_of(taken, settings::Scope::global, "terminal")
			== std::vector<std::string>{"Super+Return"},
		"other defaults are untouched");
	// The same chord given to an action by its own line is a duplicate on the
	// later line, and the first keeps it.
	settings::Parsed own = settings::parse(
		"[shortcuts]\nlauncher = Super+Space\n[actions]\nSuper+Space = canvas.x/y\n");
	check(error_on_line(own, 4) && settings::resolve(own).plugin_actions.empty(),
		"an action's own line beats a later [actions] line for a chord");
}

void actions_template() {
	std::string text = settings::template_text();
	check(text.find("\n[actions]\n") != std::string::npos
			&& text.find("# Super+Shift+M = canvas.audio/volume-mute") != std::string::npos,
		"the template holds an [actions] section with a commented example");
	settings::Parsed parsed = settings::parse(text);
	check(parsed.errors.empty() && parsed.actions.empty(),
		"the template's [actions] binds nothing and parses clean");
}

void actions_edits() {
	// A missing section is appended; the entries replace each other, the
	// comments stay.
	settings::File file{"[shortcuts]\nlauncher = Super+Space\n"};
	auto first = file.set_plugin_actions({{chord("Super+Shift+M"), "canvas.audio/volume-mute"}});
	check(first.has_value() && first->text ==
			"[shortcuts]\nlauncher = Super+Space\n\n[actions]\n"
			"Super+Shift+M = canvas.audio/volume-mute\n",
		"set_plugin_actions appends the section and the line");
	settings::File second{
		"[actions]\n# keep me\nSuper+Shift+M = canvas.audio/volume-mute\n\n[commands]\nSuper+B = foot\n"};
	auto replaced = second.set_plugin_actions({
		{chord("Super+Shift+M"), "canvas.audio/volume-up"},
		{chord("Super+Shift+N"), "canvas.audio/volume-down"}});
	check(replaced.has_value() && replaced->text ==
			"[actions]\n# keep me\nSuper+Shift+M = canvas.audio/volume-up\n"
			"Super+Shift+N = canvas.audio/volume-down\n\n[commands]\nSuper+B = foot\n",
		"the section's entries are replaced in place, its comment and the rest of the file stay");
	settings::File reloaded{replaced->text};
	check(reloaded.resolved().plugin_actions.size() == 2
			&& reloaded.resolved().plugin_actions[1].action == "canvas.audio/volume-down",
		"the written file resolves to what was set");
	auto emptied = second.set_plugin_actions({});
	check(emptied.has_value() && emptied->text ==
			"[actions]\n# keep me\n\n[commands]\nSuper+B = foot\n",
		"an empty list removes the entries and keeps the section");

	// Taking chords: from an action with a file line, and from a command.
	settings::File holders{
		"[shortcuts]\nterminal = Super+Return\n\n[commands]\nSuper+K = foot\n\n[actions]\n"};
	auto taking = holders.set_plugin_actions({
		{chord("Super+Return"), "canvas.x/y"}, {chord("Super+K"), "canvas.x/z"}});
	check(taking.has_value() && taking->moved.size() == 2
			&& taking->moved[0].action == "terminal"
			&& taking->moved[1].action.empty() && taking->moved[1].command == "foot",
		"the actions taking an action's chord and a command's chord report both losers");
	check(taking->text == "[shortcuts]\n\n[commands]\n\n[actions]\n"
			"Super+Return = canvas.x/y\nSuper+K = canvas.x/z\n",
		"the losers' lines went, the plugin actions were written");
}

void actions_are_taken_from() {
	std::string held =
		"[shortcuts]\nlauncher = Super+Space\n\n[actions]\nSuper+K = canvas.x/y\n"
		"Super+J = canvas.x/z\n";
	// A registry action taking a chord from a plugin action.
	settings::File by_action{held};
	auto action_edit = by_action.set_action(settings::Scope::global, "terminal",
		std::optional{chords({"Super+K"})});
	check(action_edit.has_value() && action_edit->moved.size() == 1
			&& action_edit->moved[0].action.empty()
			&& action_edit->moved[0].plugin_action == "canvas.x/y"
			&& action_edit->moved[0].keys == chords({"Super+K"}),
		"an action taking a plugin action's chord reports the plugin action");
	check(action_edit->text ==
			"[shortcuts]\nlauncher = Super+Space\nterminal = Super+K\n\n[actions]\n"
			"Super+J = canvas.x/z\n",
		"the plugin action's line went, the other stays");
	// [commands] taking one.
	settings::File by_commands{held};
	auto commands_edit = by_commands.set_commands({{chord("Super+J"), "foot"}});
	check(commands_edit.has_value() && commands_edit->moved.size() == 1
			&& commands_edit->moved[0].plugin_action == "canvas.x/z",
		"a command taking a plugin action's chord reports the plugin action");
	check(commands_edit->text ==
			"[shortcuts]\nlauncher = Super+Space\n\n[actions]\nSuper+K = canvas.x/y\n"
			"\n[commands]\nSuper+J = foot\n",
		"the command was written, the plugin action's line went");
}

void actions_edit_errors() {
	settings::File file{settings::template_text()};
	auto dup = file.set_plugin_actions({
		{chord("Super+B"), "canvas.x/y"}, {chord("Super+B"), "canvas.x/z"}});
	check(!dup.has_value() && dup.error() == "chord 'Super+B' given twice",
		"a chord twice in the new plugin actions is an error");
	auto bad = file.set_plugin_actions({{chord("Super+B"), "volume-up"}});
	check(!bad.has_value()
			&& bad.error() == "'volume-up' is not a plugin action: write <plugin id>/<action id>",
		"a name that is no plugin action's is an error");
}

void scope_names_round_trip() {
	for (settings::Scope scope : {settings::Scope::global, settings::Scope::overview}) {
		check(settings::parse_scope(settings::scope_name(scope)) == scope,
			std::format("scope '{}' parses back to itself", settings::scope_name(scope)));
	}
	check(settings::scope_name(settings::Scope::global) == "global"
			&& settings::scope_name(settings::Scope::overview) == "overview",
		"the scopes are named global and overview");
	check(!settings::parse_scope("Global").has_value() && !settings::parse_scope("").has_value()
			&& !settings::parse_scope("shortcuts").has_value(),
		"any other text is no scope");
}

// The [input] defaults: key repeat 25 a second after 600 ms, tap-to-click on
// with the fingers choosing the button, typing pauses the touchpad, both
// pointers at speed 0 with adaptive acceleration, buttons not swapped; the
// keyboard names empty, which is xkbcommon's own default.
void input_defaults() {
	settings::Resolved defaults = settings::resolve(settings::parse(""));
	check(defaults.keyboard_layout.empty() && defaults.keyboard_variant.empty()
			&& defaults.keyboard_model.empty() && defaults.keyboard_options.empty(),
		"no keyboard name is set by default");
	check(defaults.repeat_rate == 25 && defaults.repeat_delay == 600,
		"the key repeat is 25 per second after 600 ms");
	check(defaults.tap_to_click && !defaults.click_areas && defaults.disable_while_typing,
		"tap on, clickfinger, typing disables the pad");
	check(defaults.mouse_speed == 0 && defaults.touchpad_speed == 0 && !defaults.mouse_flat
			&& !defaults.touchpad_flat && !defaults.left_handed,
		"libinput's own speed, adaptive, right-handed");
}

void input_values_resolve() {
	settings::Parsed parsed = settings::parse(
		"[input]\n"
		"keyboard-layout = us,ru\n"
		"keyboard-variant = dvorak,\n"
		"keyboard-model = pc105\n"
		"keyboard-options = grp:alt_shift_toggle,caps:escape\n"
		"repeat-rate = off\n"
		"repeat-delay = 250\n"
		"tap-to-click = off\n"
		"touchpad-click = areas\n"
		"disable-while-typing = off\n"
		"mouse-speed = -40\n"
		"touchpad-speed = 100\n"
		"mouse-acceleration = flat\n"
		"touchpad-acceleration = flat\n"
		"left-handed = on\n");
	check(parsed.errors.empty(), "every [input] line parses");
	settings::Resolved resolved = settings::resolve(parsed);
	check(resolved.keyboard_layout == "us,ru" && resolved.keyboard_variant == "dvorak,"
			&& resolved.keyboard_model == "pc105"
			&& resolved.keyboard_options == "grp:alt_shift_toggle,caps:escape",
		"the keyboard names resolve as the text written");
	check(resolved.repeat_rate == 0 && resolved.repeat_delay == 250,
		"repeat-rate off is 0, repeat-delay is in ms");
	check(!resolved.tap_to_click && resolved.click_areas && !resolved.disable_while_typing,
		"tap, click method and typing resolve");
	check(resolved.mouse_speed == -40 && resolved.touchpad_speed == 100
			&& resolved.mouse_flat && resolved.touchpad_flat && resolved.left_handed,
		"speeds, acceleration and handedness resolve");
}

// A keyboard name is a line of text: a value with spaces stands, an empty
// one is the default, the first line wins like any setting's.
void text_settings_parse() {
	settings::Parsed parsed = settings::parse("[input]\nkeyboard-layout =   us , ru  \n"
		"keyboard-variant =\nkeyboard-model = a\nkeyboard-model = b\n");
	check(parsed.errors.empty(), "text lines parse without errors");
	settings::Resolved resolved = settings::resolve(parsed);
	check(resolved.keyboard_layout == "us , ru", "a text is trimmed at its ends only");
	check(resolved.keyboard_variant.empty(), "a text line without a value is empty");
	check(resolved.keyboard_model == "a", "the first line of a text wins");
	check(settings::line_of(parsed, *settings::find_param("keyboardModel")) == 4,
		"the line in force is the first");
	check(settings::line_of(parsed, *settings::find_param("keyboardOptions")) == 0,
		"a text the file does not give has no line");
	check(error_on_line(settings::parse("[input]\nkeyboard-layout = us\tru\n"), 2),
		"a control character in a text is an error");
	check(error_on_line(settings::parse("[input]\nrepeat-rate = 0\n"), 2),
		"repeat-rate takes off, not 0");
	check(error_on_line(settings::parse("[input]\nmouse-speed = 101\n"), 2)
			&& error_on_line(settings::parse("[input]\ntouchpad-speed = -101\n"), 2),
		"a speed is held to -100 to 100");
	check(error_on_line(settings::parse("[input]\ntouchpad-click = both\n"), 2),
		"a click method is fingers or areas");
	check(error_on_line(settings::parse("[input]\nmouse-acceleration = fast\n"), 2),
		"an acceleration profile is adaptive or flat");
}

// The in-place edit of a text row: rewritten where it is, appended where it is
// not, empty writing `name =`, and a value the file cannot hold refused.
void text_settings_edit() {
	const settings::Field &layout = *settings::find_param("keyboardLayout");
	const std::string before = "[input]\n# kept\nkeyboard-layout = us\nrepeat-delay = 300\n";
	settings::File file{before};
	auto edit = file.set_text(layout, "  de,ru ");
	check(edit.has_value()
			&& edit->text == "[input]\n# kept\nkeyboard-layout = de,ru\nrepeat-delay = 300\n",
		"a text rewrites its line and keeps the rest");
	settings::File emptied{before};
	auto cleared = emptied.set_text(layout, "");
	check(cleared.has_value()
			&& cleared->text == "[input]\n# kept\nkeyboard-layout =\nrepeat-delay = 300\n"
			&& settings::File{cleared->text}.resolved().keyboard_layout.empty(),
		"an empty text writes `name =` and resolves to empty");
	settings::File bare{"[shortcuts]\nlauncher = Super+Space\n"};
	auto appended = bare.set_text(*settings::find_param("keyboardModel"), "pc104");
	check(appended.has_value()
			&& appended->text == "[shortcuts]\nlauncher = Super+Space\n"
				"\n[input]\nkeyboard-model = pc104\n",
		"a text in a missing section appends the section");
	settings::File refused{before};
	check(!refused.set_text(layout, "us\nru").has_value(),
		"a text with a line break is refused");
	check(!refused.set(layout, 1).has_value(), "a number is not a text's value");
	check(!refused.set_text(*settings::find_param("repeatRate"), "x").has_value(),
		"a text is not a number row's value");
	check(refused.text() == before, "a refused edit leaves the file as it was");

	settings::File speeds{before};
	auto speed = speeds.set(*settings::find_param("mouseSpeed"), -25);
	check(speed.has_value()
			&& settings::File{speed->text}.resolved().mouse_speed == -25,
		"a negative speed is written and resolves");
}

// The first-run file lists the [input] section before [session], with the
// empty names written as `name =`.
void input_template_and_help() {
	std::string text = settings::template_text();
	check(text.find("\n[input]\n") != std::string::npos
			&& text.find("\n[input]\n") < text.find("\n[session]\n"),
		"the template holds [input] before [session]");
	check(text.find("\nkeyboard-layout =\n") != std::string::npos,
		"an empty text is written as `name =`");
	std::string help = settings::fields_help();
	check(help.find("[input]") != std::string::npos
			&& help.find("keyboard-layout = xkb layout names") != std::string::npos
			&& help.find("default empty") != std::string::npos,
		"--help lists the text rows with what they take and an empty default");
}

// The screens' idle time: ten minutes by default, a count of minutes, or
// `off`, beside the idle lock and apart from it.
void screen_off_idle_setting() {
	check(settings::screen_off_idle.fallback == 10, "the screens turn off after ten minutes");
	check(settings::resolve(settings::parse("")).screen_off_idle_minutes == 10,
		"a file without it resolves to the default");
	check(settings::resolve(settings::parse("[session]\nscreen-off-idle = 3\n"))
			.screen_off_idle_minutes == 3, "a count of minutes");
	check(settings::resolve(settings::parse("[session]\nscreen-off-idle = off\n"))
			.screen_off_idle_minutes == 0, "off is 0: never");
	settings::Resolved both = settings::resolve(settings::parse(
		"[session]\nlock-idle = 2\nscreen-off-idle = 4\n"));
	check(both.lock_idle_minutes == 2 && both.screen_off_idle_minutes == 4,
		"the lock and the screens have times of their own");
	check(error_at(settings::parse("[session]\nscreen-off-idle = 0\n"), 2,
			std::format("screen-off-idle must be {}", settings::allowed(settings::screen_off_idle))),
		"0 is an error: off is spelled off");
	check(settings::find_param("screenOffIdleMinutes") == &settings::screen_off_idle
			&& settings::find_field("session", "screen-off-idle") == &settings::screen_off_idle,
		"the row is found by its key and by its settings.set name");
}

} // namespace

int main() {
	chords_parse_and_format();
	chords_case_insensitive();
	canonical_modifier_order();
	the_super_tap();
	the_super_double_tap();
	validation_per_scope();
	registry_defaults();
	precedence_file_beats_default();
	precedence_first_line_wins();
	precedence_none();
	precedence_taken_from_default_holders();
	errors_carry_line_numbers();
	the_table_is_well_formed();
	every_setting_round_trips();
	bad_values_are_errors();
	first_line_of_a_setting_wins();
	template_and_help_list_every_setting();
	set_writes_every_setting();
	edit_keeps_every_other_byte();
	edit_appends_into_missing_section();
	edit_reports_moved();
	edit_back_to_defaults();
	edit_errors();
	overview_resolution();
	actions_parse_and_resolve();
	actions_bad_lines();
	actions_share_the_chord_table();
	actions_template();
	actions_edits();
	actions_are_taken_from();
	actions_edit_errors();
	scope_names_round_trip();
	input_defaults();
	input_values_resolve();
	text_settings_parse();
	text_settings_edit();
	input_template_and_help();
	screen_off_idle_setting();

	return unit::summary();
}
