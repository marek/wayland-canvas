// Unit test for src/remote/mac_shell.cpp: the Mac's commands run one at a time, in the order asked,
// except that a command asked `first` goes ahead of the others that wait, and a command that is no
// longer wanted when its turn comes is answered as one that did not run. The Mac is a stand-in
// `ssh` that logs the command it was given. Run via `meson test` (test 'remote-mac-shell').

#include <glib.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "remote/children.h"
#include "remote/mac_shell.h"

namespace {

using unit::check;
using namespace remote;
namespace fsys = std::filesystem;
using Words = std::vector<std::string>;

constexpr int wait_ms = 10000;

std::string log_path;

// Runs the default main context until `done` holds; false when it does not in time.
bool wait_for(const std::function<bool()> &done, int timeout_ms = wait_ms) {
	const guint tick = g_timeout_add(5, [](gpointer) -> gboolean { return G_SOURCE_CONTINUE; }, nullptr);
	const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
	while (!done() && std::chrono::steady_clock::now() < until) {
		g_main_context_iteration(nullptr, TRUE);
	}
	g_source_remove(tick);
	return done();
}

// The commands the stand-in ssh was given, in the order it ran them.
Words ran() {
	std::ifstream file(log_path);
	Words commands;
	for (std::string line; std::getline(file, line);) {
		commands.push_back(line);
	}
	return commands;
}

const SshTarget target{.user = "marek", .host = "192.0.2.1", .port = 0, .control_path = "unused"};

// What the shell answered, in the order it answered.
struct Answers {
	Words log;

	MacRunner::Done to(const std::string &name) {
		return [this, name](std::optional<std::string> output) {
			log.push_back(name + (output ? " ran" : " did not run"));
		};
	}
};

void check_none_left(Children &children) {
	bool done = false;
	children.end_all(2000, [&done] { done = true; });
	check(wait_for([&done] { return done; }), "no program is left running");
}

void commands_run_in_the_order_asked() {
	fsys::remove(log_path);
	Children children;
	MacShell shell(children, target);
	Answers answers;
	shell.run("slow", "", answers.to("slow"));
	shell.run("icons", "", answers.to("icons"));
	shell.run("pbpaste", "", answers.to("pbpaste"));
	check(wait_for([&] { return answers.log.size() == 3; }), "all three were answered");
	check(ran() == Words({"slow", "icons", "pbpaste"}), "in the order they were asked");
	check_none_left(children);
}

void a_command_asked_first_goes_ahead_of_the_others_that_wait() {
	fsys::remove(log_path);
	Children children;
	MacShell shell(children, target);
	Answers answers;
	shell.run("slow", "", answers.to("slow"));
	shell.run("icons", "", answers.to("icons"));
	shell.run("pbpaste", "", answers.to("pbpaste"));
	shell.run("raise-1", "", answers.to("raise-1"), {.first = true});
	shell.run("close", "", answers.to("close"));
	shell.run("raise-2", "", answers.to("raise-2"), {.first = true});
	check(wait_for([&] { return answers.log.size() == 6; }), "all six were answered");
	check(ran() == Words({"slow", "raise-1", "raise-2", "icons", "pbpaste", "close"}),
		"the raises went ahead of what waited, in the order they were asked, and the one running was not stopped");
	check_none_left(children);
}

void a_command_that_is_not_wanted_when_its_turn_comes_does_not_run() {
	fsys::remove(log_path);
	Children children;
	MacShell shell(children, target);
	Answers answers;
	bool wanted = true;
	shell.run("slow", "", answers.to("slow"));
	shell.run("raise-late", "", answers.to("raise-late"), {.first = true, .wanted = [&wanted] { return wanted; }});
	shell.run("raise-kept", "", answers.to("raise-kept"), {.first = true});
	shell.run("icons", "", answers.to("icons"));
	wanted = false;
	check(wait_for([&] { return answers.log.size() == 4; }), "all four were answered");
	check(ran() == Words({"slow", "raise-kept", "icons"}), "the raise that was no longer wanted did not reach the Mac");
	check(answers.log == Words({"slow ran", "raise-late did not run", "raise-kept ran", "icons ran"}),
		"it was answered as one that did not run, in its turn");
	check_none_left(children);
}

void a_command_that_is_wanted_runs() {
	fsys::remove(log_path);
	Children children;
	MacShell shell(children, target);
	Answers answers;
	shell.run("slow", "", answers.to("slow"));
	shell.run("raise", "", answers.to("raise"), {.first = true, .wanted = [] { return true; }});
	check(wait_for([&] { return answers.log.size() == 2; }), "both were answered");
	check(ran() == Words({"slow", "raise"}), "a raise that is still wanted runs");
	check_none_left(children);
}

void an_answer_to_a_dropped_command_may_ask_for_more() {
	fsys::remove(log_path);
	Children children;
	MacShell shell(children, target);
	Answers answers;
	shell.run("slow", "", answers.to("slow"));
	shell.run("dropped", "", [&](std::optional<std::string> output) {
		answers.log.push_back(output ? "dropped ran" : "dropped did not run");
		shell.run("again", "", answers.to("again"));
	}, {.first = true, .wanted = [] { return false; }});
	check(wait_for([&] { return answers.log.size() == 3; }), "all were answered");
	check(ran() == Words({"slow", "again"}), "what its answer asked for ran");
	check_none_left(children);
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	const std::string root = std::string(env != nullptr && *env != '\0' ? env : "tmp") + "/unit/remote-mac-shell";
	std::error_code ec;
	fsys::remove_all(root, ec);
	fsys::create_directories(root + "/bin", ec);
	log_path = fsys::absolute(root).string() + "/ran.log";
	const std::string ssh = root + "/bin/ssh";
	{
		std::ofstream script(ssh);
		script << "#!/bin/sh\n"
			"for last; do :; done\n"
			"echo \"$last\" >> \"$MAC_SHELL_LOG\"\n"
			"case \"$last\" in slow) sleep 0.3;; esac\n"
			"echo '{\"ok\":true}'\n";
	}
	fsys::permissions(ssh, fsys::perms::owner_all, ec);
	const std::string path = fsys::absolute(root + "/bin").string() + ":" + std::getenv("PATH");
	setenv("PATH", path.c_str(), 1);
	setenv("MAC_SHELL_LOG", log_path.c_str(), 1);

	commands_run_in_the_order_asked();
	a_command_asked_first_goes_ahead_of_the_others_that_wait();
	a_command_that_is_not_wanted_when_its_turn_comes_does_not_run();
	a_command_that_is_wanted_runs();
	an_answer_to_a_dropped_command_may_ask_for_more();
	return unit::summary();
}
