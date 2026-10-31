// Unit tests for src/remote/mac_commands.cpp: raise, close and resize each run their script on the
// Mac, and the one line the Mac answers is read and told to the caller. The Mac is a runner the test
// answers by hand. Run via `meson test` (test 'remote-mac-commands').

#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "check.h"
#include "remote/mac/scripts.h"
#include "remote/mac_commands.h"

namespace {

using unit::check;
using namespace remote;
using Log = std::vector<std::string>;

// Holds what was run, and answers it when the test says.
class Runner : public MacRunner {
public:
	struct Job {
		std::string command;
		std::string input;
		Done done;
		MacRunOptions options;
	};

	using MacRunner::run;
	void run(std::string command, std::string input, Done done, MacRunOptions options) override {
		jobs.push_back({std::move(command), std::move(input), std::move(done), std::move(options)});
	}

	// Answers the oldest job that has not been, with what the Mac printed.
	void answer(std::optional<std::string> output) {
		Done done = std::move(jobs.front().done);
		jobs.erase(jobs.begin());
		done(std::move(output));
	}

	std::vector<Job> jobs;
};

class Told : public MacCommandsEvents {
public:
	void raise_answered(std::int64_t window, bool worked) override {
		log.push_back(std::format("raise {} {}", window, worked ? "worked" : "failed"));
	}
	void close_answered(std::int64_t window, const mac::Reply &reply) override {
		log.push_back(reply.ok ? std::format("close {} worked", window)
			: std::format("close {} refused: {}", window, reply.reason));
	}
	void resize_answered(std::int64_t window, const mac::Reply &reply) override {
		log.push_back(reply.ok ? std::format("resize {} worked", window)
			: std::format("resize {} refused: {}", window, reply.reason));
	}

	Log log;
};

const std::string worked = R"({"ok":true})";

std::string refused(const std::string &reason) {
	return std::format(R"({{"ok":false,"reason":"{}"}})", reason);
}

bool runs(const Runner &runner, const mac::Command &want) {
	return runner.jobs.size() == 1 && runner.jobs[0].command == want.line && runner.jobs[0].input == want.input;
}

void a_raise_runs_the_raise_script() {
	Runner runner;
	Told told;
	MacCommands commands(runner, told);
	commands.raise(400, 101);
	check(runs(runner, mac::raise_command(400, 101)), "one raise script, for that pid and window");
	check(told.log.empty(), "nothing is told before the Mac answers");
	runner.answer(worked + "\n");
	check(told.log == Log{"raise 101 worked"}, "a raise that worked says so");
}

void a_raise_that_did_not_work_says_so() {
	Runner runner;
	Told told;
	MacCommands commands(runner, told);
	commands.raise(400, 101);
	runner.answer(refused("Accessibility is not granted to the SSH side") + "\n");
	commands.raise(400, 102);
	runner.answer(std::nullopt);
	commands.raise(400, 103);
	runner.answer(std::string("not json\n"));
	check(told.log == Log{"raise 101 failed", "raise 102 failed", "raise 103 failed"},
		"a refusal, a command that did not run and an answer that is none all failed");
}

void the_answer_is_the_last_line() {
	Runner runner;
	Told told;
	MacCommands commands(runner, told);
	commands.raise(400, 101);
	runner.answer("osascript noise\n" + worked + "\n");
	check(told.log == Log{"raise 101 worked"}, "what comes before the last line is not read");
}

void a_close_runs_its_script_and_tells_how_it_ended() {
	Runner runner;
	Told told;
	MacCommands commands(runner, told);
	commands.close(400, 4000000000);
	check(runs(runner, mac::close_command(400, 4000000000)), "one close script, for that pid and window");
	runner.answer(worked);
	check(told.log == Log{"close 4000000000 worked"}, "a close that worked says so");

	commands.close(400, 7);
	runner.answer(refused("the window has no close button"));
	commands.close(400, 8);
	runner.answer(std::nullopt);
	check(told.log == Log{"close 4000000000 worked", "close 7 refused: the window has no close button",
			"close 8 refused: the command did not run"},
		"the Mac's reason is told, and that the command did not run");
}

void a_resize_runs_its_script_and_tells_how_it_ended() {
	Runner runner;
	Told told;
	MacCommands commands(runner, told);
	commands.resize(400, 101, 640, 480);
	check(runs(runner, mac::resize_command(400, 101, 640, 480)), "one resize script, with the size in points");
	runner.answer(worked);
	check(told.log == Log{"resize 101 worked"}, "a resize that worked says so");
	commands.resize(400, 101, 1, 1);
	runner.answer(refused("the window cannot be resized"));
	check(told.log == Log{"resize 101 worked", "resize 101 refused: the window cannot be resized"},
		"a refusal is told");
}

void an_answer_after_the_commands_are_gone_is_dropped() {
	Runner runner;
	Told told;
	auto commands = std::make_unique<MacCommands>(runner, told);
	commands->raise(400, 101);
	commands->close(400, 102);
	commands.reset();
	runner.answer(worked);
	runner.answer(refused("late"));
	check(told.log.empty(), "answers to commands that are gone tell nothing");
}

void a_raise_goes_ahead_of_the_other_commands_and_a_close_or_resize_does_not() {
	Runner runner;
	Told told;
	MacCommands commands(runner, told);
	commands.raise(400, 101);
	commands.close(400, 102);
	commands.resize(400, 103, 640, 480);
	check(runner.jobs.size() == 3 && runner.jobs[0].options.first && !runner.jobs[1].options.first
			&& !runner.jobs[2].options.first,
		"only the raise asks to go first");
}

void a_raise_asks_whether_it_is_still_wanted_when_its_turn_comes() {
	Runner runner;
	Told told;
	bool wanted = true;
	MacCommands commands(runner, told);
	commands.raise(400, 101, [&wanted] { return wanted; });
	commands.raise(400, 102);
	check(runner.jobs[0].options.wanted && runner.jobs[0].options.wanted(), "a raise with a waiter runs while it waits");
	wanted = false;
	check(!runner.jobs[0].options.wanted(), "and does not run once the wait is over");
	check(!runner.jobs[1].options.wanted, "a raise with no waiter is never dropped");
}

void a_raise_is_not_wanted_once_the_commands_are_gone() {
	Runner runner;
	Told told;
	auto commands = std::make_unique<MacCommands>(runner, told);
	commands->raise(400, 101, [] { return true; });
	commands.reset();
	check(!runner.jobs[0].options.wanted(), "a raise of commands that are gone does not run");
}

} // namespace

int main() {
	a_raise_runs_the_raise_script();
	a_raise_that_did_not_work_says_so();
	the_answer_is_the_last_line();
	a_close_runs_its_script_and_tells_how_it_ended();
	a_resize_runs_its_script_and_tells_how_it_ended();
	an_answer_after_the_commands_are_gone_is_dropped();
	a_raise_goes_ahead_of_the_other_commands_and_a_close_or_resize_does_not();
	a_raise_asks_whether_it_is_still_wanted_when_its_turn_comes();
	a_raise_is_not_wanted_once_the_commands_are_gone();
	return unit::summary();
}
