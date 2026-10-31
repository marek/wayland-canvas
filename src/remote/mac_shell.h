#pragma once

#include <deque>
#include <functional>
#include <optional>
#include <string>

#include "remote/children.h"
#include "remote/ssh_command.h"

namespace remote {

// Where a command stands in the queue of the Mac's commands.
struct MacRunOptions {
	// Runs ahead of the commands queued without it, behind the others that have it.
	bool first = false;
	// Asked when the command's turn comes: a command it says is no longer wanted is answered
	// as one that did not run.
	std::function<bool()> wanted;
};

// What runs a command on the Mac: the session's shell, or a test's stand-in for it.
class MacRunner {
public:
	// The command's standard output when it ended with status 0; null when it did not start,
	// failed, took too long or was no longer wanted.
	using Done = std::function<void(std::optional<std::string>)>;

	virtual ~MacRunner() = default;
	// Runs `command` as the Mac's shell reads it, with `input` on its standard input.
	virtual void run(std::string command, std::string input, Done done, MacRunOptions options) = 0;
	void run(std::string command, std::string input, Done done) {
		run(std::move(command), std::move(input), std::move(done), {});
	}
};

// The commands the session runs on the Mac over its ssh connection, one at a time in the order
// they were asked for, each with a time to finish in; a command asked `first` goes ahead of the
// others that wait.
class MacShell : public MacRunner {
public:
	MacShell(Children &children, SshTarget target);
	// A command under way is left to Children to end, and its `done` never runs.
	~MacShell() override = default;
	MacShell(const MacShell &) = delete;
	MacShell &operator=(const MacShell &) = delete;

	using MacRunner::run;
	void run(std::string command, std::string input, Done done, MacRunOptions options) override;

private:
	struct Job {
		std::string command;
		std::string input;
		Done done;
		bool first = false;
		std::function<bool()> wanted;
	};

	// Starts the jobs at the head of the queue that are still wanted, until one runs.
	void next();
	void start(Job job);
	void finish(std::optional<std::string> output);

	Children &children_;
	SshTarget target_;
	std::deque<Job> queue_;
	std::optional<Job> running_;
	SubprocessPtr process_;
	Timer deadline_;
	Lifetime life_;
};

} // namespace remote
