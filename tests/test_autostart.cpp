// Unit tests for src/apps/autostart.cpp: the entries a login starts, read from
// scratch $XDG_CONFIG_HOME and $XDG_CONFIG_DIRS written to $CANVAS_TMP/unit/autostart,
// and the rule that names an app as autostarted. Run via `meson test` (test 'autostart').

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "apps/autostart.h"
#include "apps/entry_lookup.h"
#include "check.h"

namespace {

using unit::check;
namespace fs = std::filesystem;

std::string root;
std::string user_dir, first_dir, second_dir; // the three autostart directories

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

const App *find(const std::vector<App> &entries, std::string_view id) {
	auto found = std::ranges::find(entries, id, &App::id);
	return found != entries.end() ? &*found : nullptr;
}

bool has(const std::vector<App> &entries, std::string_view id) {
	return find(entries, id) != nullptr;
}

void write_entries() {
	entry(user_dir, "plain.desktop", "Plain");
	entry(first_dir, "system-only.desktop", "System only");
	entry(second_dir, "second-only.desktop", "Second only");

	// the first copy of a file name wins: the user's, then the first directory's
	entry(user_dir, "both.desktop", "User copy");
	entry(first_dir, "both.desktop", "First copy");
	entry(first_dir, "chain.desktop", "First chain");
	entry(second_dir, "chain.desktop", "Second chain");

	// a hidden copy shadows the ones after it, and so does one this desktop leaves out
	entry(user_dir, "hidden-copy.desktop", "Hidden copy", "Hidden=true\n");
	entry(first_dir, "hidden-copy.desktop", "Shadowed");
	entry(user_dir, "other-desktop-copy.desktop", "Other desktop copy", "OnlyShowIn=GNOME;\n");
	entry(first_dir, "other-desktop-copy.desktop", "Shadowed too");
	entry(first_dir, "hidden.desktop", "Hidden", "Hidden=true\n");
	entry(first_dir, "hidden-false.desktop", "Hidden false", "Hidden=false\n");

	entry(first_dir, "gnome-disabled.desktop", "Disabled", "X-GNOME-Autostart-enabled=false\n");
	entry(first_dir, "gnome-enabled.desktop", "Enabled", "X-GNOME-Autostart-enabled=true\n");

	entry(first_dir, "try-missing.desktop", "Try missing", "TryExec=no-such-binary-xyzzy\n");
	entry(first_dir, "try-present.desktop", "Try present", "TryExec=sh\n");
	entry(first_dir, "try-absolute.desktop", "Try absolute", "TryExec=/bin/sh\n");
	entry(first_dir, "try-absolute-missing.desktop", "Try absolute missing",
		"TryExec=/no/such/dir/binary\n");

	entry(first_dir, "only-wlroots.desktop", "Only wlroots", "OnlyShowIn=GNOME;wlroots;\n");
	entry(first_dir, "only-canvas.desktop", "Only canvas", "OnlyShowIn=wayland-canvas\n");
	entry(first_dir, "only-others.desktop", "Only others", "OnlyShowIn=GNOME;KDE;\n");
	entry(first_dir, "only-case.desktop", "Only case", "OnlyShowIn=Wlroots;\n");
	entry(first_dir, "not-canvas.desktop", "Not canvas", "NotShowIn=KDE;wayland-canvas;\n");
	entry(first_dir, "not-others.desktop", "Not others", "NotShowIn=GNOME;KDE;\n");
	entry(first_dir, "only-and-not.desktop", "Only and not",
		"OnlyShowIn=wlroots;\nNotShowIn=wlroots;\n");

	// what is not an entry of Type Application in a file directly in the directory
	put(first_dir, "readme.txt", "[Desktop Entry]\nType=Application\nName=Text\nExec=text\n");
	entry(first_dir, "nested/nested.desktop", "Nested");
	put(first_dir, "link.desktop", "[Desktop Entry]\nType=Link\nName=Link\nURL=https://x\n");
	put(first_dir, "no-exec.desktop", "[Desktop Entry]\nType=Application\nName=No exec\n");
	fs::create_directories(fs::path(first_dir) / "directory.desktop");
}

void the_directories_and_their_precedence() {
	const std::vector<App> entries = autostart_entries();

	check(has(entries, "plain.desktop"), "a file of $XDG_CONFIG_HOME/autostart");
	check(has(entries, "system-only.desktop"), "a file of the first $XDG_CONFIG_DIRS directory");
	check(has(entries, "second-only.desktop"), "a file of the second $XDG_CONFIG_DIRS directory");

	const App *both = find(entries, "both.desktop");
	check(both != nullptr && both->name == "User copy", "the user's copy of a file name wins");
	check(std::ranges::count(entries, "both.desktop", &App::id) == 1,
		"a file name is one entry, not one per copy");
	const App *chain = find(entries, "chain.desktop");
	check(chain != nullptr && chain->name == "First chain",
		"the first of the system directories wins over the second");

	check(!has(entries, "hidden-copy.desktop"),
		"a user's hidden copy hides the system copy as well");
	check(!has(entries, "other-desktop-copy.desktop"),
		"a user's copy left out by OnlyShowIn shadows the system copy");
}

void the_entries_left_out() {
	const std::vector<App> entries = autostart_entries();

	check(!has(entries, "hidden.desktop"), "Hidden=true leaves an entry out");
	check(has(entries, "hidden-false.desktop"), "Hidden=false does not");
	check(!has(entries, "gnome-disabled.desktop"), "X-GNOME-Autostart-enabled=false leaves it out");
	check(has(entries, "gnome-enabled.desktop"), "X-GNOME-Autostart-enabled=true does not");

	check(!has(entries, "try-missing.desktop"), "a TryExec binary not on PATH leaves it out");
	check(has(entries, "try-present.desktop"), "a TryExec binary on PATH keeps it");
	check(has(entries, "try-absolute.desktop"), "an absolute TryExec that runs keeps it");
	check(!has(entries, "try-absolute-missing.desktop"), "an absolute TryExec that is missing does not");

	check(has(entries, "only-wlroots.desktop"), "OnlyShowIn naming wlroots keeps it");
	check(has(entries, "only-canvas.desktop"), "OnlyShowIn naming wayland-canvas keeps it");
	check(!has(entries, "only-others.desktop"), "OnlyShowIn naming other desktops leaves it out");
	check(!has(entries, "only-case.desktop"), "desktop names are compared exactly");
	check(!has(entries, "not-canvas.desktop"), "NotShowIn naming wayland-canvas leaves it out");
	check(has(entries, "not-others.desktop"), "NotShowIn naming other desktops keeps it");
	check(!has(entries, "only-and-not.desktop"), "a desktop in both lists is left out");

	check(!has(entries, "readme.txt") && !has(entries, "nested.desktop")
			&& !has(entries, "nested-nested.desktop"),
		"only .desktop files directly in the directory count");
	check(!has(entries, "link.desktop"), "an entry of another Type is left out");
	check(!has(entries, "no-exec.desktop"), "an entry without Exec is left out");
	check(!has(entries, "directory.desktop"), "a directory is not an entry");
}

// The desktop is the compositor's own two names whatever the environment the
// login manager left holds: clients and systemd's autostart see those.
void the_desktop_is_the_compositors() {
	for (const char *current : {"Foo:GNOME", "wayland-canvas:wlroots", "", "GNOME;KDE"}) {
		setenv("XDG_CURRENT_DESKTOP", current, 1);
		const std::vector<App> entries = autostart_entries();
		const std::string when = std::format("with $XDG_CURRENT_DESKTOP \"{}\"", current);
		check(has(entries, "only-wlroots.desktop") && has(entries, "only-canvas.desktop")
				&& !has(entries, "only-others.desktop"),
			when + ": OnlyShowIn is read against wayland-canvas and wlroots");
		check(!has(entries, "not-canvas.desktop") && has(entries, "not-others.desktop"),
			when + ": and so is NotShowIn");
	}
	unsetenv("XDG_CURRENT_DESKTOP");
	const std::vector<App> entries = autostart_entries();
	check(has(entries, "only-canvas.desktop") && !has(entries, "not-canvas.desktop"),
		"with it unset the desktop is the same");
}

void the_default_directories() {
	const std::string home = root + "/home-dir";
	entry(home + "/.config/autostart", "from-home.desktop", "From home");
	setenv("HOME", home.c_str(), 1);
	unsetenv("XDG_CONFIG_HOME");
	unsetenv("XDG_CONFIG_DIRS");
	const std::vector<App> entries = autostart_entries();
	check(has(entries, "from-home.desktop"), "$XDG_CONFIG_HOME defaults to ~/.config");
	check(!has(entries, "plain.desktop") && !has(entries, "system-only.desktop"),
		"the scratch directories are not read once the variables are unset");
}

// An entry as the launcher's list would hold it.
App app(std::string_view id, std::string_view extra = {}) {
	return App::parse(std::format("[Desktop Entry]\nType=Application\nName={0}\nExec={0}\n{1}",
		id, extra), id, "").value();
}

void an_app_counts_as_autostarted() {
	const std::vector<App> installed{
		app("org.mozilla.firefox.desktop"),
		app("chat.desktop", "StartupWMClass=ChatClass\n"),
		app("notes.desktop"),
		app("calc.desktop"),
	};
	const std::vector<App> autostart{
		app("org.mozilla.firefox.desktop"),
		app("chat.desktop"),
		app("tray-only.desktop", "StartupWMClass=TrayClass\n"),
	};
	auto counts = [&](std::string_view app_id) {
		return autostarted(autostart, app_id, find_entry(installed, app_id));
	};

	check(counts("firefox"),
		"the entry the app id names has the id of an autostart entry");
	check(counts("ChatClass"), "so does one named by its StartupWMClass");
	check(counts("tray-only"),
		"an autostart entry no launcher entry names counts when the app id names it");
	check(counts("TrayClass"), "also by its StartupWMClass");
	check(counts("TRAY-ONLY"), "and ignoring case, by the entry rule");
	check(!counts("notes"), "an installed entry no autostart entry shares is not autostarted");
	check(!counts("calc"), "another one that is not");
	check(!counts("unknown"), "an app id no entry names is not autostarted");
	check(!counts(""), "an empty app id is not autostarted");
	check(!autostarted({}, "firefox", find_entry(installed, "firefox")),
		"nothing is autostarted without autostart entries");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/autostart";
	std::error_code ec;
	fs::remove_all(root, ec);

	user_dir = root + "/user/autostart";
	first_dir = root + "/first/autostart";
	second_dir = root + "/second/autostart";
	setenv("XDG_CONFIG_HOME", (root + "/user").c_str(), 1);
	setenv("XDG_CONFIG_DIRS", (root + "/first:" + root + "/second").c_str(), 1);
	setenv("XDG_CURRENT_DESKTOP", "Foo:GNOME", 1);
	write_entries();

	the_directories_and_their_precedence();
	the_entries_left_out();
	the_desktop_is_the_compositors();
	an_app_counts_as_autostarted();
	the_default_directories();

	fs::remove_all(root, ec);
	return unit::summary();
}
