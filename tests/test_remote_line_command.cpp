// Unit test for src/remote/line_command.cpp: a program's lines as they come, its input, how it
// ends, a program that cannot start, and a command destroyed while it runs. Run via `meson test`
// (test 'remote-line-command').

#include <glib.h>

#include <chrono>
#include <cstddef>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "remote/children.h"
#include "remote/line_command.h"

namespace {

using unit::check;
using namespace remote;
using Words = std::vector<std::string>;

constexpr int wait_ms = 10000;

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

struct Recorder : LineCommandEvents {
	Words lines;
	// whether the command had ended when each line came
	std::vector<bool> ended_before;
	bool ended_called = false;
	std::string error_text;
	int exit_status = -2;
	std::function<void()> on_line;
	std::function<void()> on_ended;

	void line(std::string text) override {
		lines.push_back(std::move(text));
		ended_before.push_back(ended_called);
		if (on_line) {
			on_line();
		}
	}

	void ended(std::string error, int status) override {
		check(!ended_called, "ended runs once");
		ended_called = true;
		error_text = std::move(error);
		exit_status = status;
		if (on_ended) {
			on_ended();
		}
	}
};

Words sh(std::string script) {
	return {"sh", "-c", std::move(script)};
}

// No program of the test is left running.
void check_none_left(Children &children) {
	bool done = false;
	children.end_all(2000, [&done] { done = true; });
	check(wait_for([&done] { return done; }), "no program is left running");
}

void lines_come_without_their_newline_and_the_end_says_how() {
	Children children;
	Recorder events;
	LineCommand command(children, sh("printf 'one\\n\\nthree'; echo 'oops.' >&2; echo 'last words.' >&2; exit 3"), "", events);
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(events.lines == Words({"one", "", "three"}), "each line, the empty one and the one with no newline");
	check(events.error_text == "last words", "the last line of its standard error, without its full stop");
	check(events.exit_status == 3, "its exit status");
	check_none_left(children);
}

void a_line_comes_while_the_command_runs() {
	Children children;
	Recorder events;
	LineCommand command(children, sh("echo first; sleep 0.4; echo second"), "", events);
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(events.lines == Words({"first", "second"}), "both lines");
	check(events.ended_before == std::vector<bool>({false, false}), "each came before the end");
	check_none_left(children);
}

void a_line_split_across_reads_comes_whole() {
	Children children;
	Recorder events;
	LineCommand command(children, sh("printf 'ab'; sleep 0.2; printf 'cd\\nef'; sleep 0.2; printf 'gh\\nij\\n'"), "", events);
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(events.lines == Words({"abcd", "efgh", "ij"}), "each line whole, wherever the reads split it");
	check_none_left(children);
}

// `count` bytes of one letter, then a newline when `newline`
Words printing(std::size_t count, bool newline) {
	return sh(std::format("head -c {} /dev/zero | tr '\\0' x{}", count, newline ? "; echo" : ""));
}

void the_longest_line_is_read_whole() {
	Children children;
	Recorder events;
	LineCommand command(children, printing(max_line_bytes, true), "", events);
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(events.lines.size() == 1 && events.lines[0].size() == max_line_bytes, "the line came whole");
	check(events.exit_status == 0 && events.error_text.empty(), "and the command ended as it chose");
	check_none_left(children);
}

void a_longer_line_ends_the_command() {
	for (const bool newline : {true, false}) {
		const std::string what = newline ? "a line over the cap" : "a line over the cap with no newline yet";
		Children children;
		Recorder events;
		LineCommand command(children, printing(max_line_bytes + 1, newline), "", events);
		check(wait_for([&events] { return events.ended_called; }), what + ": the command ended");
		check(events.lines.empty(), what + ": none of it is a line");
		check(events.error_text == "it printed a line longer than 4 MiB", what + ": the end says why");
		check_none_left(children);
	}
}

// A command still printing when its line passes the cap does not get to finish.
void a_command_that_goes_on_is_ended() {
	Children children;
	Recorder events;
	LineCommand command(children, printing(3 * max_line_bytes, false), "", events);
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(events.exit_status == -1 && events.lines.empty(), "it was ended, and none of it is a line");
	check_none_left(children);
}

void the_input_is_written_and_closed() {
	Children children;
	Recorder events;
	LineCommand command(children, {"cat"}, "a\nb\n", events);
	check(wait_for([&events] { return events.ended_called; }), "cat ended, so its input was closed");
	check(events.lines == Words({"a", "b"}), "its input came back");
	check(events.exit_status == 0, "with status 0");
	check_none_left(children);
}

void a_program_that_cannot_start_ends_from_the_loop() {
	Children children;
	Recorder events;
	LineCommand command(children, {"/nonexistent/wayland-canvas-program"}, "", events);
	check(!events.ended_called, "it does not end inside the constructor");
	check(wait_for([&events] { return events.ended_called; }), "it ends from the main loop");
	check(events.exit_status == -1 && !events.error_text.empty(), "with no status, and why");
	check(events.lines.empty(), "and no line");
	check_none_left(children);
}

void a_signal_is_no_exit_status() {
	Children children;
	Recorder events;
	LineCommand command(children, sh("kill -9 $$"), "", events);
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(events.exit_status == -1, "a signal's end is -1");
	check_none_left(children);
}

void a_command_may_be_destroyed_by_its_line() {
	Children children;
	Recorder events;
	std::unique_ptr<LineCommand> command = std::make_unique<LineCommand>(children,
		sh("while true; do echo tick; sleep 0.05; done"), "", events);
	events.on_line = [&command] { command.reset(); };
	check(wait_for([&command] { return command == nullptr; }), "the first line destroyed the command");
	const std::size_t heard = events.lines.size();
	wait_for([] { return false; }, 400);
	check(heard == 1 && events.lines.size() == 1 && !events.ended_called, "and nothing is said after that");
	check_none_left(children);
}

void a_command_may_be_destroyed_by_its_end() {
	Children children;
	Recorder events;
	std::unique_ptr<LineCommand> command = std::make_unique<LineCommand>(children, sh("echo done"), "", events);
	events.on_ended = [&command] { command.reset(); };
	check(wait_for([&events] { return events.ended_called; }), "the command ended");
	check(command == nullptr && events.lines == Words({"done"}), "it was destroyed by its own end");
	check_none_left(children);
}

} // namespace

int main() {
	lines_come_without_their_newline_and_the_end_says_how();
	a_line_comes_while_the_command_runs();
	a_line_split_across_reads_comes_whole();
	the_longest_line_is_read_whole();
	a_longer_line_ends_the_command();
	a_command_that_goes_on_is_ended();
	the_input_is_written_and_closed();
	a_program_that_cannot_start_ends_from_the_loop();
	a_signal_is_no_exit_status();
	a_command_may_be_destroyed_by_its_line();
	a_command_may_be_destroyed_by_its_end();
	return unit::summary();
}
