#pragma once

#include <deque>
#include <functional>
#include <optional>
#include <string>

#include "remote/children.h"
#include "remote/ssh_command.h"

namespace remote {

// What runs a command on the Mac: the session's shell, or a test's stand-in for it.
class MacRunner {
public:
	// The command's standard output when it ended with status 0; null when it did not start,
	// failed or took too long.
	using Done = std::function<void(std::optional<std::string>)>;

	virtual ~MacRunner() = default;
	// Runs `command` as the Mac's shell reads it, with `input` on its standard input.
	virtual void run(std::string command, std::string input, Done done) = 0;
};

// The commands the session runs on the Mac over its ssh connection, one at a time in the order
// they were asked for, each with a time to finish in.
class MacShell : public MacRunner {
public:
	MacShell(Children &children, SshTarget target);
	// A command under way is left to Children to end, and its `done` never runs.
	~MacShell() override = default;
	MacShell(const MacShell &) = delete;
	MacShell &operator=(const MacShell &) = delete;

	void run(std::string command, std::string input, Done done) override;

private:
	struct Job {
		std::string command;
		std::string input;
		Done done;
	};

	void next();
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
