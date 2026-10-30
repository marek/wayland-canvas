// Unit tests for src/restore/relaunch.cpp and the restore's half of the launch trace
// (src/windows/launches.cpp): what the entries decide for a saved app, and a relaunch
// of scratch entries ($CANVAS_TMP/unit/relaunch) that really starts the apps its
// decisions name. Run via `meson test` (test 'relaunch').

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "apps/apps.h"
#include "apps/autostart.h"
#include "check.h"
#include "core/wlr.h"
#include "restore/relaunch.h"
#include "windows/launches.h"

namespace {

using unit::check;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

std::string root;
std::string applications, autostart_dir; // the scratch entry directories

void put(const std::string &dir, const std::string &file, std::string_view contents) {
	fs::create_directories(fs::path(dir) / fs::path(file).parent_path());
	std::ofstream out(dir + "/" + file, std::ios::binary);
	check(out.good(), std::format("cannot write {}/{}", dir, file));
	out << contents;
}

// An application entry with `exec` and `extra` lines after its required keys.
void entry(const std::string &dir, const std::string &file, std::string_view exec,
		std::string_view extra = {}) {
	put(dir, file, std::format("[Desktop Entry]\nType=Application\nName={0}\nExec={1}\n{2}",
		file, exec, extra));
}

// An entry that records the pid of the shell it runs in to `<root>/<name>.pid`,
// with a field code after it that the launch must not pass on.
void recording_entry(const std::string &dir, const std::string &name, std::string_view extra = {}) {
	entry(dir, name + ".desktop",
		std::format("sh -c \"echo $$ > {}/{}.pid\" %U", root, name), extra);
}

std::optional<std::string> read_file(const std::string &path) {
	std::ifstream in(path, std::ios::binary);
	if (!in.good()) {
		return std::nullopt;
	}
	std::ostringstream text;
	text << in.rdbuf();
	return text.str();
}

// The text of `path` once it exists and ends with a newline: what a command
// writes in one go.
std::optional<std::string> wait_for_file(const std::string &path) {
	for (int tries = 0; tries < 250; tries++) {
		std::optional<std::string> text = read_file(path);
		if (text.has_value() && text->ends_with('\n')) {
			return text;
		}
		std::this_thread::sleep_for(20ms);
	}
	return std::nullopt;
}

std::string pid_file(const std::string &name) {
	return std::format("{}/{}.pid", root, name);
}

void write_entries() {
	recording_entry(applications, "alpha");
	recording_entry(applications, "beta"); // an autostart entry of the same file name
	recording_entry(autostart_dir, "beta");
	recording_entry(applications, "gnome-only");
	recording_entry(autostart_dir, "gnome-only", "OnlyShowIn=GNOME;\n");
	recording_entry(autostart_dir, "auto-only");
	recording_entry(applications, "quiet", "NoDisplay=true\n");
	entry(applications, "broken.desktop", "%U"); // no command left once the field code goes
	entry(applications, "term.desktop", "mytool one two", "Terminal=true\n");

	const std::string terminal = root + "/terminal.sh";
	put(root, "terminal.sh",
		std::format("#!/bin/sh\nprintf '%s\\n' \"$*\" > {}/terminal.args\n", root));
	chmod(terminal.c_str(), 0755);
	setenv("TERMINAL", terminal.c_str(), 1);
}

void the_decision(const Apps &apps) {
	const std::vector<App> autostart = autostart_entries();
	auto decide = [&](std::string_view app_id) {
		return decide_relaunch(app_id, apps.entries(), autostart);
	};

	RelaunchDecision alpha = decide("alpha");
	check(alpha.outcome == Relaunched::launched && alpha.entry != nullptr
			&& alpha.entry->id == "alpha.desktop",
		"an app with an entry and no autostart is to be launched, by its entry");
	check(decide("ALPHA").outcome == Relaunched::launched,
		"the entry is the one the app id names by the shared rule");
	RelaunchDecision quiet = decide("quiet");
	check(quiet.outcome == Relaunched::launched && quiet.entry != nullptr
			&& quiet.entry->id == "quiet.desktop",
		"a NoDisplay entry is launched too");

	RelaunchDecision beta = decide("beta");
	check(beta.outcome == Relaunched::autostarted && beta.entry == nullptr,
		"an app whose entry an autostart entry shares is skipped");
	check(decide("auto-only").outcome == Relaunched::autostarted,
		"an app named by an autostart entry alone is skipped");
	check(decide("gnome-only").outcome == Relaunched::launched,
		"an autostart entry left out for this desktop does not skip the app");

	RelaunchDecision ghost = decide("ghost");
	check(ghost.outcome == Relaunched::no_entry && ghost.entry == nullptr,
		"an app no entry names is not launched");
	check(decide("").outcome == Relaunched::no_entry, "an empty app id names no entry");
}

void the_trace_answers_for_a_restore_launch() {
	Launches launches;
	check(!launches.restore_for(getpid()).has_value(), "nothing is traced before a launch");

	launches.add_restore(getpid(), 7);
	check(launches.restore_for(getpid()) == std::optional<RestoreToken>{7},
		"a pid the restore launched answers its token");
	check(!launches.spot_for(getpid()).has_value(),
		"a restore's launch is not an overview spot");

	// a process of its own, whose ancestor is the launched one
	int hold[2];
	check(pipe(hold) == 0, "pipe");
	const pid_t child = fork();
	if (child == 0) {
		close(hold[1]);
		char byte;
		(void)!read(hold[0], &byte, 1);
		_exit(0);
	}
	close(hold[0]);
	check(launches.restore_for(child) == std::optional<RestoreToken>{7},
		"a descendant of the launched process answers the token");
	launches.add_restore(child, 9);
	check(launches.restore_for(child) == std::optional<RestoreToken>{9}
			&& launches.restore_for(getpid()) == std::optional<RestoreToken>{7},
		"the nearest launch answers");
	close(hold[1]);
	waitpid(child, nullptr, 0);

	launches.add_restore(-1, 3);
	check(!launches.restore_for(-1).has_value(), "a failed spawn records nothing");
}

void the_relaunch() {
	EntryLookup entries;
	Launches launches;
	const std::vector<RelaunchApp> saved{
		{.app_id = "beta", .token = 20},
		{.app_id = "ghost", .token = 21},
		{.app_id = "alpha", .token = 22},
		{.app_id = "broken", .token = 23},
		{.app_id = "auto-only", .token = 24},
		{.app_id = "term", .token = 25},
		{.app_id = "gnome-only", .token = 26},
	};
	const std::vector<Relaunched> results = relaunch(saved, entries, launches);

	const std::vector<Relaunched> expected{
		Relaunched::autostarted, Relaunched::no_entry, Relaunched::launched,
		Relaunched::failed, Relaunched::autostarted, Relaunched::launched,
		Relaunched::launched,
	};
	check(results == expected, "each saved app's result, in the order given");

	const std::optional<std::string> alpha = wait_for_file(pid_file("alpha"));
	check(alpha.has_value(), "the launched app ran its entry's Exec");
	if (alpha.has_value()) {
		const pid_t pid = std::atoi(alpha->c_str());
		check(launches.restore_for(pid) == std::optional<RestoreToken>{22},
			"its launch is in the trace with the token handed in");
	}
	const std::optional<std::string> gnome_only = wait_for_file(pid_file("gnome-only"));
	check(gnome_only.has_value()
			&& launches.restore_for(std::atoi(gnome_only->c_str()))
				== std::optional<RestoreToken>{26},
		"an app whose autostart entry is left out is launched and traced");

	const std::optional<std::string> args = wait_for_file(root + "/terminal.args");
	check(args.has_value() && *args == "-e mytool one two\n",
		"Terminal=true runs the entry inside the terminal");

	check(!read_file(pid_file("beta")).has_value(), "an autostarted app was not started");
	check(!read_file(pid_file("auto-only")).has_value(), "nor was an autostart-only entry");
}

} // namespace

int main() {
	// the failed start the test makes on purpose logs an error
	wlr_log_init(WLR_SILENT, nullptr);
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/relaunch";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root);
	root = fs::absolute(root).string();

	applications = root + "/data/applications";
	autostart_dir = root + "/config/autostart";
	setenv("XDG_DATA_HOME", (root + "/data").c_str(), 1);
	setenv("XDG_DATA_DIRS", (root + "/system").c_str(), 1);
	setenv("XDG_CONFIG_HOME", (root + "/config").c_str(), 1);
	setenv("XDG_CONFIG_DIRS", (root + "/etc").c_str(), 1);
	// what a login manager left: the desktop an autostart entry is read against is ours
	setenv("XDG_CURRENT_DESKTOP", "GNOME", 1);
	write_entries();

	Apps apps;
	apps.load();
	the_decision(apps);
	the_trace_answers_for_a_restore_launch();
	the_relaunch();

	fs::remove_all(root, ec);
	return unit::summary();
}
