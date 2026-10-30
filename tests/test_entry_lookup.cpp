// Unit tests for src/apps/entry_lookup.cpp: the desktop entry an app id names,
// over entries written to $CANVAS_TMP/unit/entry-lookup and read by Apps the way
// the launcher reads them. Run via `meson test` (test 'entry-lookup').

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>
#include <wayland-server-core.h>

#include "apps/apps.h"
#include "apps/entry_lookup.h"
#include "check.h"

namespace {

using unit::check;
namespace fs = std::filesystem;

std::string root;
std::string user_apps, system_apps, extra_apps; // the three applications directories

void put(const std::string &dir, const std::string &file, std::string_view contents) {
	fs::create_directories(fs::path(dir) / fs::path(file).parent_path());
	std::FILE *out = std::fopen((dir + "/" + file).c_str(), "wb");
	check(out != nullptr, std::format("cannot write {}/{}", dir, file));
	if (out != nullptr) {
		std::fwrite(contents.data(), 1, contents.size(), out);
		std::fclose(out);
	}
}

// An application entry named `name`, with `extra` lines after its required keys.
void entry(const std::string &dir, const std::string &file, std::string_view name,
		std::string_view extra = {}) {
	put(dir, file, std::format("[Desktop Entry]\nType=Application\nName={0}\nExec={0}\n{1}",
		name, extra));
}

// The entry id `app_id` names in `apps`, or "-" for none.
std::string named(const Apps &apps, std::string_view app_id) {
	const App *app = find_entry(apps.entries(), app_id);
	return app != nullptr ? std::string{entry_id(*app)} : "-";
}

void write_entries() {
	// the id is the app id: beats a class and a case-insensitive id
	entry(user_apps, "foo.desktop", "Foo");
	entry(user_apps, "Foo.desktop", "Foo upper");
	entry(user_apps, "foo-class.desktop", "Foo class", "StartupWMClass=foo\n");

	// the id, ignoring case, beats a class and a reverse-DNS last part
	entry(user_apps, "calc.desktop", "Calc");
	entry(user_apps, "calc-class.desktop", "Calc class", "StartupWMClass=Calc\n");
	entry(user_apps, "org.x.Calc.desktop", "Calc x");

	// a class exactly, then ignoring case; two at one step: the id that sorts first
	entry(user_apps, "browser-b.desktop", "Browser B", "StartupWMClass=navigator-x\n");
	entry(user_apps, "browser-a.desktop", "Browser A", "StartupWMClass=Navigator-X\n");
	entry(user_apps, "browser-c.desktop", "Browser C", "StartupWMClass=NAVIGATOR-y\n");
	entry(user_apps, "browser-d.desktop", "Browser D", "StartupWMClass=navigator-y\n");

	// a class beats a last part
	entry(user_apps, "org.gnome.viewer.desktop", "Viewer");
	entry(user_apps, "pdf.desktop", "PDF", "StartupWMClass=viewer\n");

	// the last dot-separated part, ignoring case
	entry(user_apps, "org.mozilla.firefox.desktop", "Firefox");

	// a subdirectory makes "dir-name"
	entry(user_apps, "kde/dolphin.desktop", "Dolphin");

	// Hidden is never a match, by id or by class, and shadows the system's copy
	entry(user_apps, "hidden.desktop", "Hidden", "Hidden=true\n");
	entry(user_apps, "ghost.desktop", "Ghost", "Hidden=true\nStartupWMClass=Ghost\n");
	entry(user_apps, "shadow.desktop", "Shadow hidden", "Hidden=true\n");
	entry(system_apps, "shadow.desktop", "Shadow system");

	// NoDisplay still names a window
	entry(user_apps, "tray.desktop", "Tray", "NoDisplay=true\n");
	entry(user_apps, "helper.desktop", "Helper", "NoDisplay=true\nStartupWMClass=Helper-Win\n");

	// an entry the launcher drops is not one
	entry(user_apps, "gone.desktop", "Gone", "TryExec=/nonexistent/bin/gone\n");

	// the user's copy wins over the system's
	entry(user_apps, "both.desktop", "Both user");
	entry(system_apps, "both.desktop", "Both system");
	entry(system_apps, "sysonly.desktop", "System only");
	entry(extra_apps, "extra.desktop", "Extra");

	// no class: an empty app id must not find it
	entry(user_apps, "plain.desktop", "Plain");
}

void the_rule_in_order(const Apps &apps) {
	check(named(apps, "foo") == "foo", "the id is the app id: the entry, over a class and over another case");
	check(named(apps, "Foo") == "Foo", "an id equal to the app id wins in its own case");
	check(named(apps, "FOO") == "Foo", "ignoring case, the id that sorts first answers");

	check(named(apps, "Calc") == "calc", "an id ignoring case beats a class and a last part");
	check(named(apps, "CALC") == "calc", "the same in any case");

	check(named(apps, "Navigator-X") == "browser-a", "a class exactly, over one ignoring case");
	check(named(apps, "navigator-x") == "browser-b", "the exact class in its own case");
	check(named(apps, "NAVIGATOR-X") == "browser-a", "ignoring case, two classes: the id that sorts first");
	check(named(apps, "Navigator-Y") == "browser-c", "ignoring case, the id that sorts first answers");

	check(named(apps, "viewer") == "pdf", "a class beats a last part");
	check(named(apps, "Viewer") == "pdf", "ignoring case, a class beats a last part");

	check(named(apps, "firefox") == "org.mozilla.firefox", "the last part of a reverse-DNS id");
	check(named(apps, "Firefox") == "org.mozilla.firefox", "the last part, ignoring case");
	check(named(apps, "mozilla") == "-", "only the last part counts");
	check(named(apps, "org.mozilla.firefox") == "org.mozilla.firefox", "a whole id");

	check(named(apps, "kde-dolphin") == "kde-dolphin", "a subdirectory's entry has its dash id");
	check(named(apps, "dolphin") == "-", "a dash id has no last part");
}

void hidden_and_no_display(const Apps &apps) {
	check(named(apps, "hidden") == "-", "a Hidden entry is never a match");
	check(named(apps, "Ghost") == "-", "nor by its class");
	check(named(apps, "shadow") == "-", "a Hidden user copy leaves the system's copy no match");

	check(named(apps, "tray") == "tray", "a NoDisplay entry is a match");
	check(named(apps, "Helper-Win") == "helper", "by its class too");
	const App *tray = find_entry(apps.entries(), "tray");
	check(tray != nullptr && tray->no_display, "the match says it is NoDisplay");
	check(apps.search("tray").empty(), "the launcher still never lists it");
	check(apps.search("helper").empty(), "nor by a search for it");
	std::vector<std::size_t> listed = apps.search("");
	bool none_hidden_from_list = true;
	for (std::size_t index : listed) {
		none_hidden_from_list = none_hidden_from_list && !apps.entries()[index].no_display;
	}
	check(none_hidden_from_list, "the whole list holds no NoDisplay entry");
}

void no_match_and_the_launchers_entries(const Apps &apps) {
	check(named(apps, "no-such-app") == "-", "no match: none");
	check(named(apps, "") == "-", "an empty app id names nothing");
	check(named(apps, "gone") == "-", "an entry whose TryExec is missing is not an entry");
	check(find_entry({}, "foo") == nullptr, "no entries: none");

	const App *both = find_entry(apps.entries(), "both");
	check(both != nullptr && both->name == "Both user", "the user's copy of an entry wins");
	check(named(apps, "sysonly") == "sysonly", "a system directory's entry is found");
	check(named(apps, "extra") == "extra", "every XDG_DATA_DIRS directory is read");
	check(named(apps, "plain") == "plain", "an entry with no class is found by its id");
}

// The scanned directories' times set well in the past, so a change after the
// read moves them whatever the clock's granularity.
void age_directories() {
	const auto past = fs::file_time_type::clock::now() - std::chrono::hours(1);
	for (const std::string &dir : {user_apps, system_apps, extra_apps}) {
		fs::last_write_time(dir, past);
	}
}

void the_lookup_follows_the_directories() {
	EntryLookup lookup;
	lookup.refresh();
	check(lookup.find("foo") != nullptr, "the first refresh reads the entries");
	check(lookup.find("late") == nullptr, "an entry not yet written is not there");

	age_directories();
	lookup.refresh();

	entry(user_apps, "late.desktop", "Late");
	lookup.refresh();
	check(lookup.find("late") != nullptr, "an entry dropped into a directory is found");

	age_directories();
	lookup.refresh();
	fs::remove(fs::path(user_apps) / "late.desktop");
	lookup.refresh();
	check(lookup.find("late") == nullptr, "an entry removed is gone");

	// a directory absent at the read and made later
	fs::remove_all(extra_apps);
	lookup.refresh();
	check(lookup.find("extra") == nullptr, "a removed directory's entries are gone");
	entry(extra_apps, "extra.desktop", "Extra");
	lookup.refresh();
	check(lookup.find("extra") != nullptr, "a directory made later is read");
}

void a_change_is_read_when_the_loop_is_idle() {
	age_directories();
	wl_event_loop *loop = wl_event_loop_create();
	int reloads = 0;
	EntryLookup lookup;
	lookup.init(loop, [&reloads] { reloads++; });

	lookup.refresh_later();
	check(lookup.find("foo") != nullptr && reloads == 0,
		"the first ask reads the entries at once: there are none to answer from");

	entry(user_apps, "later.desktop", "Later");
	lookup.refresh_later();
	lookup.refresh_later();
	check(lookup.find("later") == nullptr && lookup.find("foo") != nullptr,
		"a changed directory is not read inside the ask: the entries it has answer");
	check(reloads == 0, "and nothing is told yet");
	wl_event_loop_dispatch(loop, 0);
	check(lookup.find("later") != nullptr && lookup.find("foo") != nullptr,
		"the loop's next idle step reads the entries again");
	check(reloads == 1, "once, however often it was asked, and it tells");

	lookup.refresh_later();
	wl_event_loop_dispatch(loop, 0);
	check(reloads == 1, "no directory changed since: nothing is read, nothing told");

	// a refresh() before the idle step has read them already: the step still tells
	age_directories();
	lookup.refresh();
	entry(user_apps, "sooner.desktop", "Sooner");
	lookup.refresh_later();
	lookup.refresh();
	check(lookup.find("sooner") != nullptr, "a refresh() reads at once");
	wl_event_loop_dispatch(loop, 0);
	check(reloads == 2, "the step that was waiting tells it");

	// the display goes before the step: it never runs
	age_directories();
	lookup.refresh();
	fs::remove(fs::path(user_apps) / "sooner.desktop");
	lookup.refresh_later();
	lookup.finish();
	wl_event_loop_dispatch(loop, 0);
	check(reloads == 2 && lookup.find("sooner") != nullptr,
		"a reload waiting for the loop is dropped by finish()");

	wl_event_loop_destroy(loop);
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/entry-lookup";
	std::error_code ec;
	fs::remove_all(root, ec);

	user_apps = root + "/user/applications";
	system_apps = root + "/system/applications";
	extra_apps = root + "/extra/applications";
	setenv("XDG_DATA_HOME", (root + "/user").c_str(), 1);
	setenv("XDG_DATA_DIRS", (root + "/system:" + root + "/extra").c_str(), 1);
	write_entries();

	Apps apps;
	apps.load();
	the_rule_in_order(apps);
	hidden_and_no_display(apps);
	no_match_and_the_launchers_entries(apps);
	the_lookup_follows_the_directories();
	a_change_is_read_when_the_loop_is_idle();

	fs::remove_all(root, ec);
	return unit::summary();
}
