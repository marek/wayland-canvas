#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "core/settings.h"
#include "core/util.h"

class Output;
class Server;

// The keyboard shortcuts as the resolved settings (core/settings.h) hold
// them: the global table, the overview table, the [commands] and [actions]
// chords and the lone Super tap. An action's `reach` decides where its chords apply; those
// of an `everywhere` action (the capture group) are tried before all else, so
// they work in the overview and while the capture UI holds the keyboard. VT
// switching is in no file and no chord can take it.
class Bindings {
public:
	explicit Bindings(Server &server);
	Bindings(const Bindings &) = delete;
	Bindings &operator=(const Bindings &) = delete;

	// True when sym with mods is a compositor shortcut, and its action has
	// run: the chords that reach everywhere first, then the global table,
	// the [commands] chords and the [actions] chords. VT switching is not
	// here: it is `handle_vt`, asked first on every path.
	bool handle(xkb_keysym_t sym, uint32_t mods, Output *output);
	// True when sym with mods names a VT (`vt_of`), and the switch has run.
	// Fixed, in no file, and no chord can take it: the way out of a stuck
	// session stays, locked ([docs/intents/shell/lock.md]), in the overview
	// and under a UI layer too.
	bool handle_vt(xkb_keysym_t sym, uint32_t mods, Output *output);
	// The VT sym with mods names: XF86Switch_VT_1 … 12, which a keymap
	// gives Ctrl+Alt+F1 … F12 (whatever else is held), or F1 … F12 with
	// exactly Ctrl+Alt. Nullopt for any other key.
	static std::optional<int> vt_of(xkb_keysym_t sym, uint32_t mods);
	// True when sym with mods is a chord of an action that reaches
	// everywhere (shots, recordings, the toolbar), and its action has run.
	bool handle_everywhere(xkb_keysym_t sym, uint32_t mods, Output *output);
	// True when sym with mods is a key the overview owns, and its action
	// has run: the [overview] keys first, then the chords that reach
	// everywhere, those of the global actions that reach the overview (the
	// launcher, the terminal) and the [commands] and [actions] chords.
	// Unmatched keys are
	// the caller's to swallow: the overview owns the keyboard.
	bool handle_overview(xkb_keysym_t sym, uint32_t mods, Output &output);
	// The lone Super tap, or with `twice` the double tap: runs the action
	// whose keys hold `Super` (`Super Super`) — the overview's first when
	// that output is in the overview, then the global one. True when an
	// action ran.
	bool handle_tap(Output *output, bool twice);
	// True when an action holds the double tap, so a single tap waits to be
	// told from the first of two.
	bool has_double_tap(Output *output) const;
	// True when sym with mods is one of the launcher's own chords: while
	// the launcher is open they close it.
	bool launcher_chord(xkb_keysym_t sym, uint32_t mods) const;
	// The step one of the window switcher's own chords makes: 1 for the one
	// that opens it on the previous window, -1 for the one that opens it on
	// the least recent, 0 for any other. While it is open they step on.
	int switcher_chord(xkb_keysym_t sym, uint32_t mods) const;

	// The chord whose action ran last: what an action that names the key
	// pressed (the quit hint) asks for.
	const settings::Chord &pressed() const { return pressed_; }

	// Rebuilds every table from the resolved settings.
	void apply(const settings::Resolved &resolved);

	// True when something runs the registry action: every action has a
	// runner, so a key bound to it never reaches the client instead.
	static bool has_runner(const settings::ActionDef &def);
	// The table an action's chords are put in. It follows from the
	// action's scope and reach, never from its group label.
	enum class Table { everywhere, global, overview };
	static Table table_of(const settings::ActionDef &def);

private:
	// One resolved chord: the runner it runs (`runner`, an index into the
	// runner table of bindings.cpp), a [commands] entry (`command`, an
	// index into command_lines_) or an [actions] entry (`plugin_action`,
	// an index into plugin_action_names_). `key` 0 is the Super tap, and with
	// `twice` the double tap. `in_overview` marks a global chord the
	// overview takes too.
	struct Bind {
		uint32_t mods = 0;
		xkb_keysym_t key = 0;
		bool twice = false;
		int runner = -1;
		int command = -1;
		int plugin_action = -1;
		bool in_overview = false;
	};

	// The bind for sym (any case) with mods exactly, or null.
	const Bind *find(xkb_keysym_t sym, uint32_t mods,
		const std::vector<Bind> &table) const;
	// The bind holding the tap (`twice`: the double tap) for that output.
	const Bind *tap_bind(Output *output, bool twice) const;
	// Runs a bind's runner or command.
	void run(const Bind &bind, Output *output);
	// Runs the bind of `table` for sym (any case) with mods exactly. True
	// when one ran.
	bool run_found(const std::vector<Bind> &table, xkb_keysym_t sym,
		uint32_t mods, Output *output);

	Server &server_;
	settings::Chord pressed_;
	std::vector<Bind> global_;     // Table::global: [shortcuts] actions, registry order
	std::vector<Bind> everywhere_; // Table::everywhere: tried before all else
	std::vector<Bind> overview_;   // Table::overview: [overview] actions
	std::vector<Bind> commands_;   // the [commands] chords
	std::vector<std::string> command_lines_;
	std::vector<Bind> plugin_actions_; // the [actions] chords
	std::vector<std::string> plugin_action_names_;
};
