// Unit tests for src/restore/: the saved session's JSON round trip and the
// checks on reading it back, the names of a window's modes, a file that cannot
// be read set aside, the freeze at an ending and its lifting, the switch
// written alone into the file as found, what a login brings back by the choice
// and the switch, and where the files live.
// Files live under $CANVAS_TMP/unit/session-store. Run via `meson test`
// (test 'session-store').

#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "check.h"
#include "core/config.h"
#include "core/fs.h"
#include "restore/saved_session.h"
#include "restore/session_store.h"

namespace {

using unit::check;
using restore::SavedDesktop;
using restore::SavedSession;
using restore::SavedWindow;
using restore::SessionStore;
using settings::RestoreChoice;

constexpr int64_t kept_at = 100;
constexpr int64_t saved_on_purpose_at = 200;

std::string root;
int case_count = 0;

// A directory no earlier case wrote in.
std::string fresh_directory() {
	return std::format("{}/case-{}", root, ++case_count);
}

bool exists(const std::string &path) {
	return std::filesystem::exists(path);
}

SavedSession example(int64_t saved_at) {
	SavedSession session;
	session.saved_at = saved_at;
	session.desktops = {
		SavedDesktop{.number = 1, .frame = {0, 0, 1920, 1080}, .scale = 1, .tiling = true},
		SavedDesktop{.number = 3, .frame = {-2200, 40, 1920, 1080}, .scale = 0.5,
			.tiling = false},
	};
	session.views = {
		{.output = "HEADLESS-1", .camera = {.cx = 960.5, .cy = 540, .zoom = 1}},
		{.output = "DP-2", .camera = {.cx = -1240, .cy = 580, .zoom = 0.5}},
	};
	SavedWindow tiled;
	tiled.app_id = "org.gnome.Nautilus";
	tiled.title = "Files \"home\" \xc3\xa9"; // a quote and a non-ASCII letter
	tiled.box = {10, 20, 900, 500};
	tiled.seat = restore::SavedSeat{.desktop = 1, .slice = {0, 0, 0.5, 1}};
	tiled.focused = true;
	SavedWindow maximized;
	maximized.app_id = "foot";
	maximized.title = "sh";
	maximized.box = {-2100, 100, 800, 600};
	maximized.mode = WindowMode::maximized;
	SavedWindow fullscreen;
	fullscreen.app_id = "mpv";
	fullscreen.box = {300, 300, 640, 360};
	fullscreen.mode = WindowMode::fullscreen;
	fullscreen.minimized = true;
	fullscreen.seat = restore::SavedSeat{.desktop = 3, .slice = {0.5, 0.25, 1, 0.5}};
	session.windows = {tiled, maximized, fullscreen};
	return session;
}

// The first fault `text` gives when it is read back; empty when it reads.
std::string fault_of(std::string_view text) {
	std::expected<SavedSession, std::string> read = restore::from_json(text);
	return read.has_value() ? std::string{} : read.error();
}

// `good` with the first `from` replaced by `to`: one field made wrong.
std::string altered(std::string good, std::string_view from, std::string_view to) {
	std::size_t at = good.find(from);
	check(at != std::string::npos, std::format("the example holds '{}'", from));
	if (at != std::string::npos) {
		good.replace(at, from.size(), to);
	}
	return good;
}

void test_round_trip() {
	SavedSession session = example(1'700'000'000);
	std::expected<SavedSession, std::string> read = restore::from_json(restore::to_json(session));
	check(read.has_value(), read.has_value() ? "" : read.error());
	check(read.has_value() && *read == session, "a session reads back as it was written");

	session.reopen = false;
	read = restore::from_json(restore::to_json(session));
	check(read.has_value() && read->reopen == std::optional<bool>{false},
		"the next login's switch is kept with the state, false as well as true");
	session.reopen.reset();
	read = restore::from_json(restore::to_json(session));
	check(read.has_value() && !read->reopen.has_value(), "no switch reads back as none");

	SavedSession bare;
	bare.desktops = {SavedDesktop{.number = 1, .frame = {0, 0, 1920, 1080}, .scale = 1,
		.tiling = false}};
	read = restore::from_json(restore::to_json(bare));
	check(read.has_value() && *read == bare, "a session with only its desktop reads back too");

	std::string time = restore::iso_time(1'700'000'000);
	check(time.size() == 25 && time[10] == 'T' && time[19] != ':' && time[22] == ':',
		std::format("a time is ISO 8601 with its offset ('{}')", time));
}

void test_fields_are_checked() {
	std::string good = restore::to_json(example(1'700'000'000));
	check(fault_of(good).empty(), "the example reads");

	check(fault_of("").find("empty") != std::string::npos, "an empty file is named so");
	check(fault_of("{").find("not JSON") != std::string::npos, "a truncated file is not JSON");
	check(fault_of("[1]").find("object") != std::string::npos, "a list is no document");

	struct Wrong {
		std::string_view from, to, names;
	};
	for (const Wrong &wrong : {
		Wrong{"\"version\" : 1", "\"version\" : 2", "version"},
		Wrong{"\"version\" : 1", "\"version\" : \"1\"", "version"},
		Wrong{"\"savedAt\" : 1700000000", "\"savedAt\" : -5", "savedAt"},
		Wrong{"\"savedAt\"", "\"savedOn\"", "savedAt"},
		Wrong{"\"scale\" : 0.5", "\"scale\" : 0", "desktops[1].scale"},
		Wrong{"\"scale\" : 0.5", "\"scale\" : \"half\"", "desktops[1].scale"},
		Wrong{"\"number\" : 3,", "\"number\" : 1,", "desktops[1].number"},
		Wrong{"\"number\" : 3,", "\"number\" : 0,", "desktops[1].number"},
		Wrong{"\"tiling\" : true", "\"tiling\" : 1", "desktops[0].tiling"},
		Wrong{"\"width\" : 1920", "\"width\" : 0", "desktops[0].frame.width"},
		Wrong{"\"zoom\" : 0.5", "\"zoom\" : -1", "views[1].zoom"},
		Wrong{"\"output\" : \"DP-2\"", "\"output\" : \"HEADLESS-1\"", "views[1].output"},
		Wrong{"\"output\" : \"DP-2\"", "\"output\" : \"\"", "views[1].output"},
		Wrong{"\"mode\" : \"maximized\"", "\"mode\" : \"tiny\"", "windows[1].mode"},
		Wrong{"\"mode\" : \"maximized\"", "\"mode\" : 2", "windows[1].mode"},
		Wrong{"\"appId\" : \"foot\"", "\"appId\" : 4", "windows[1].appId"},
		Wrong{"\"minimized\" : true", "\"minimized\" : \"yes\"", "windows[2].minimized"},
		Wrong{"\"desktop\" : 3,", "\"desktop\" : 2,", "windows[2].seat.desktop"},
		Wrong{"\"x1\" : 0.5", "\"x1\" : 0", "windows[0].seat"},
		Wrong{"\"x1\" : 0.5", "\"x1\" : 1.5", "windows[0].seat.x1"},
		Wrong{"\"height\" : 360", "\"height\" : 0", "windows[2].box.height"},
		Wrong{"\"windows\"", "\"windowz\"", "windows"},
	}) {
		std::string why = fault_of(altered(good, wrong.from, wrong.to));
		check(!why.empty() && why.find(wrong.names) != std::string::npos,
			std::format("'{}' for '{}' names {} ('{}')", wrong.to, wrong.from, wrong.names,
				why));
	}

	// Two windows holding the focus is a state no session was in.
	check(fault_of(altered(good, "\"focused\" : false", "\"focused\" : true"))
			.find("focused") != std::string::npos,
		"two windows with the focus is named");

	// A session with no desktops would leave a restore with none to put the windows on.
	SavedSession none = example(1'700'000'000);
	none.desktops.clear();
	check(fault_of(restore::to_json(none)).find("desktops") != std::string::npos,
		"a session with no desktops is named");
}

void test_mode_names() {
	check(window_mode_name(WindowMode::normal) == "normal"
			&& window_mode_name(WindowMode::maximized) == "maximized"
			&& window_mode_name(WindowMode::fullscreen) == "fullscreen",
		"each mode is spelled as the file spells it");
	for (WindowMode mode : {WindowMode::normal, WindowMode::maximized, WindowMode::fullscreen}) {
		check(window_mode_named(window_mode_name(mode)) == std::optional<WindowMode>{mode},
			std::format("'{}' names its mode back", window_mode_name(mode)));
	}
	check(!window_mode_named("tiny").has_value() && !window_mode_named("").has_value(),
		"a text that is no mode's name is no mode");

	std::string why = fault_of(altered(restore::to_json(example(kept_at)),
		"\"mode\" : \"maximized\"", "\"mode\" : \"tiny\""));
	check(why.find("must be normal, maximized or fullscreen") != std::string::npos,
		std::format("a wrong mode says which ones there are ('{}')", why));
}

void set_env(const char *name, const char *value) {
	if (value != nullptr) {
		setenv(name, value, 1);
	} else {
		unsetenv(name);
	}
}

// $XDG_STATE_HOME when it is an absolute path, else $HOME/.local/state when
// $HOME is one; the files have no place when neither is.
void test_state_directory() {
	auto saved = [](const char *name) {
		const char *value = std::getenv(name);
		return value != nullptr ? std::optional<std::string>{value} : std::nullopt;
	};
	std::optional<std::string> xdg = saved("XDG_STATE_HOME");
	std::optional<std::string> home = saved("HOME");

	struct Case {
		const char *xdg, *home;
		std::string expected;
		const char *what;
	};
	for (const Case &each : {
		Case{"/state", "/home/me", "/state/wayland-canvas", "an absolute $XDG_STATE_HOME is used"},
		Case{nullptr, "/home/me", "/home/me/.local/state/wayland-canvas",
			"an unset $XDG_STATE_HOME falls back to $HOME's .local/state"},
		Case{"state", "/home/me", "/home/me/.local/state/wayland-canvas",
			"a relative $XDG_STATE_HOME falls back as well"},
		Case{"", "/home/me", "/home/me/.local/state/wayland-canvas",
			"an empty $XDG_STATE_HOME falls back as well"},
		Case{nullptr, "home", "", "a relative $HOME has no place"},
		Case{nullptr, nullptr, "", "no $HOME has no place"},
	}) {
		set_env("XDG_STATE_HOME", each.xdg);
		set_env("HOME", each.home);
		check(restore::state_directory() == each.expected, each.what);
	}

	set_env("XDG_STATE_HOME", xdg.has_value() ? xdg->c_str() : nullptr);
	set_env("HOME", home.has_value() ? home->c_str() : nullptr);
}

void test_unreadable_file_is_set_aside() {
	std::string dir = fresh_directory();
	SessionStore store(dir);
	std::string current = dir + "/" + config::session_file;
	std::string saved = dir + "/" + config::saved_session_file;
	std::filesystem::create_directories(dir);

	fs::write_text_atomic(current, "{\"version\": 1, \"savedAt\": ");
	fs::write_text_atomic(saved, restore::to_json(example(saved_on_purpose_at)));
	std::optional<SavedSession> back = store.login(RestoreChoice::logout);
	check(!back.has_value(), "a file that cannot be read brings nothing back");
	check(!exists(current) && exists(current + config::set_aside_suffix),
		"it is renamed beside itself, with the suffix");
	check(fs::read_text_file(current + config::set_aside_suffix)
			== std::optional<std::string>{"{\"version\": 1, \"savedAt\": "},
		"and kept as it was");
	check(exists(saved), "the other file is not touched");
	check(store.saved_at() == std::optional<int64_t>{saved_on_purpose_at},
		"and its time is known");

	// A field wrong, not the syntax: the same.
	std::string wrong = altered(restore::to_json(example(kept_at)), "\"mode\" : \"maximized\"",
		"\"mode\" : \"huge\"");
	fs::write_text_atomic(saved, wrong);
	SessionStore again(dir);
	back = again.login(RestoreChoice::saved);
	check(!back.has_value() && !exists(saved) && exists(saved + config::set_aside_suffix),
		"a saved session with a field wrong is set aside as well");
	check(!again.saved_at().has_value(), "and it has no time");

	// No desktops: the same.
	SavedSession no_desktops = example(kept_at);
	no_desktops.desktops.clear();
	fs::write_text_atomic(current, restore::to_json(no_desktops));
	SessionStore third(dir);
	back = third.login(RestoreChoice::logout);
	check(!back.has_value() && !exists(current) && exists(current + config::set_aside_suffix),
		"a session with no desktops is set aside as well");
}

void test_write_whole() {
	std::string dir = fresh_directory();
	SessionStore store(dir);
	check(!exists(dir), "the directory is made when something is written");
	check(store.keep(example(kept_at)), "the state is kept");
	std::string current = dir + "/" + config::session_file;
	check(exists(current), "in session.json");
	bool leftover = false;
	for (const auto &entry : std::filesystem::directory_iterator(dir)) {
		leftover = leftover || entry.path().filename() != config::session_file;
	}
	check(!leftover, "with no temporary file left beside it");
	check(!exists(dir + "/" + config::saved_session_file), "and no saved session");
	std::optional<std::string> text = fs::read_text_file(current);
	check(text.has_value() && restore::from_json(*text).has_value(), "the file reads back");
}

void test_freeze() {
	std::string dir = fresh_directory();
	SessionStore store(dir);
	std::string current = dir + "/" + config::session_file;
	check(!store.frozen(), "a store starts unfrozen");
	check(store.keep(example(kept_at)), "the state is kept while the session runs");

	SavedSession ending = example(kept_at + 1);
	check(store.end(ending, true), "the ending is saved");
	check(store.frozen(), "and from then on the state is frozen");
	std::optional<std::string> written = fs::read_text_file(current);
	std::expected<SavedSession, std::string> read = restore::from_json(written.value_or(""));
	ending.reopen = true;
	check(read.has_value() && *read == ending, "the file holds the ending, with the switch");

	// Windows closing and clients dying: the canvas empties, and nothing is written.
	SavedSession emptied;
	emptied.saved_at = kept_at + 2;
	check(!store.keep(emptied), "a state kept after the ending is refused");
	check(!store.end(emptied, std::nullopt), "a second ending is refused");
	check(!store.save(emptied), "so is Save now");
	check(fs::read_text_file(current) == written, "session.json is as the ending left it");
	check(!exists(dir + "/" + config::saved_session_file), "and no saved session was written");
	check(!store.saved_at().has_value(), "Save now left no time");
}

// An ending with the clients already going writes nothing: the last file
// stays, and the write that was waiting is refused when it comes.
void test_freeze_without_writing() {
	std::string dir = fresh_directory();
	SessionStore store(dir);
	std::string current = dir + "/" + config::session_file;
	check(store.keep(example(kept_at)), "the state is kept while the session runs");
	std::optional<std::string> written = fs::read_text_file(current);

	store.freeze();
	check(store.frozen(), "the state is frozen");
	check(fs::read_text_file(current) == written, "freezing wrote nothing");

	// The clients went first: the canvas is empty when the waiting write comes.
	SavedSession emptied;
	emptied.saved_at = kept_at + 1;
	check(!store.keep(emptied), "a write that was waiting is refused");
	check(!store.end(emptied, std::nullopt), "so is an ending that comes after");
	check(!store.save(emptied), "and Save now");
	check(fs::read_text_file(current) == written, "session.json is the last write");
	check(!exists(dir + "/" + config::saved_session_file), "and no saved session was written");

	std::expected<SavedSession, std::string> read = restore::from_json(written.value_or(""));
	check(read.has_value() && *read == example(kept_at) && !read->reopen.has_value(),
		"it holds the state kept, with no switch");
}

// A shutdown called off: the session goes on, and what the ending froze is
// kept again.
void test_thaw() {
	std::string dir = fresh_directory();
	SessionStore store(dir);
	std::string current = dir + "/" + config::session_file;
	check(store.end(example(kept_at), std::nullopt), "the ending is saved");
	check(store.frozen() && !store.keep(example(kept_at + 1)), "and the state is frozen");

	store.thaw();
	check(!store.frozen(), "the freeze is lifted");
	check(store.keep(example(kept_at + 2)), "the state is kept again");
	std::expected<SavedSession, std::string> read =
		restore::from_json(fs::read_text_file(current).value_or(""));
	check(read.has_value() && *read == example(kept_at + 2) && !read->reopen.has_value(),
		"session.json holds the state kept after it, with no switch");
	check(store.save(example(saved_on_purpose_at)), "Save now writes again");
	check(store.saved_at() == std::optional<int64_t>{saved_on_purpose_at}, "and has its time");

	SavedSession ending = example(kept_at + 3);
	check(store.end(ending, std::nullopt) && store.frozen(),
		"a later ending is taken, as the first was");
}

// An ending while a restore has not put the canvas back writes no snapshot:
// the file stays as the login found it, with the switch alone changed.
void test_switch_alone() {
	std::string dir = fresh_directory();
	SessionStore store(dir);
	std::string current = dir + "/" + config::session_file;
	check(!store.set_switch(true) && !exists(dir),
		"with no file there is nothing to put the switch in, and none is made");

	check(store.keep(example(kept_at)), "the state is kept");
	std::optional<std::string> found = fs::read_text_file(current);
	store.freeze();
	check(store.set_switch(true), "the switch is written into the file");
	check(store.frozen(), "the state stays frozen");
	std::expected<SavedSession, std::string> read =
		restore::from_json(fs::read_text_file(current).value_or(""));
	SavedSession expected = example(kept_at);
	expected.reopen = true;
	check(read.has_value() && *read == expected, "the file holds the state as found and the switch");
	check(!store.keep(example(kept_at + 1)), "a later write is still refused");

	check(store.set_switch(false), "the switch is changed");
	read = restore::from_json(fs::read_text_file(current).value_or(""));
	check(read.has_value() && read->reopen == std::optional<bool>{false} && read->windows
			== expected.windows, "to false, the rest as found");
	store.thaw();
	check(store.set_switch(std::nullopt), "a shutdown called off takes it out again");
	check(fs::read_text_file(current) == found, "and the file is byte for byte as it was found");

	fs::write_text_atomic(current, "{\"version\": 1, \"savedAt\": ");
	check(!store.set_switch(true), "a file that cannot be read gets no switch");
	check(!exists(current) && exists(current + config::set_aside_suffix),
		"it is set aside, as at a login");
}

// What the next login brings back, as the time it was saved says: kept_at for
// session.json, saved_on_purpose_at for saved-session.json.
std::optional<int64_t> login_brings(RestoreChoice choice, std::optional<bool> reopen,
		bool has_saved = true) {
	std::string dir = fresh_directory();
	SessionStore last(dir);
	last.save(example(saved_on_purpose_at));
	if (!has_saved) {
		std::filesystem::remove(dir + "/" + config::saved_session_file);
	}
	last.end(example(kept_at), reopen);

	SessionStore next(dir);
	std::optional<SavedSession> back = next.login(choice);
	return back.has_value() ? std::optional<int64_t>{back->saved_at} : std::nullopt;
}

void test_decision() {
	constexpr std::optional<int64_t> state = kept_at;
	constexpr std::optional<int64_t> saved = saved_on_purpose_at;
	constexpr std::optional<int64_t> nothing = std::nullopt;
	struct Case {
		RestoreChoice choice;
		std::optional<bool> reopen;
		std::optional<int64_t> brings;
		std::string_view what;
	};
	for (const Case &c : {
		Case{RestoreChoice::logout, std::nullopt, state, "logout, no switch: the state at the end"},
		Case{RestoreChoice::logout, true, state, "logout, switch on: the state at the end"},
		Case{RestoreChoice::logout, false, nothing, "logout, switch off: nothing"},
		Case{RestoreChoice::saved, std::nullopt, saved, "saved, no switch: the saved session"},
		Case{RestoreChoice::saved, true, state, "saved, switch on: the state at the end"},
		Case{RestoreChoice::saved, false, saved, "saved, switch off: the saved session"},
		Case{RestoreChoice::off, std::nullopt, nothing, "off, no switch: nothing"},
		Case{RestoreChoice::off, true, state, "off, switch on: the state at the end"},
		Case{RestoreChoice::off, false, nothing, "off, switch off: nothing"},
	}) {
		check(login_brings(c.choice, c.reopen) == c.brings, c.what);
	}
	check(login_brings(RestoreChoice::saved, std::nullopt, false) == nothing,
		"saved with nothing saved on purpose brings nothing");
	check(login_brings(RestoreChoice::saved, false, false) == nothing,
		"saved, switch off, nothing saved: nothing");

	// A switch is used once, and the logins after it follow the choice again.
	std::string dir = fresh_directory();
	SessionStore last(dir);
	last.save(example(saved_on_purpose_at));
	last.end(example(kept_at), false);
	SessionStore first(dir);
	check(!first.login(RestoreChoice::logout).has_value(),
		"the login after a switch off brings nothing under logout");
	std::optional<std::string> text = fs::read_text_file(dir + "/" + config::session_file);
	std::expected<SavedSession, std::string> file = restore::from_json(text.value_or(""));
	check(file.has_value() && !file->reopen.has_value() && file->saved_at == kept_at,
		"the switch is dropped from the file and the state stays");
	SessionStore second(dir);
	std::optional<SavedSession> then = second.login(RestoreChoice::logout);
	check(then.has_value() && then->saved_at == kept_at && !then->reopen.has_value(),
		"the login after that follows the choice again");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/session-store";
	std::error_code ec;
	std::filesystem::remove_all(root, ec);
	std::filesystem::create_directories(root, ec);

	test_round_trip();
	test_fields_are_checked();
	test_mode_names();
	test_state_directory();
	test_unreadable_file_is_set_aside();
	test_write_whole();
	test_freeze();
	test_freeze_without_writing();
	test_thaw();
	test_switch_alone();
	test_decision();

	std::filesystem::remove_all(root, ec);
	return unit::summary();
}
