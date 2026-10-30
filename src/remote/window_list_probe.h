#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "remote/children.h"
#include "remote/glib_async.h"
#include "remote/line_command.h"
#include "remote/ssh_command.h"

namespace remote {

// The first line the Mac's window-list script prints, which is all the check reads of it: the
// script is ended with that line.
class WindowListProbe : public LineCommandEvents {
public:
	struct Outcome {
		// The window list's line; null when the script ended, or took too long, without one.
		std::optional<std::string> line;
		// Why there is no line: the last line of the script's standard error, and how it ended
		// (-1 when a signal ended it, or it never started).
		std::string error_text;
		int exit_status = 0;
	};
	// Called once, from the command's own callback or the main loop; the caller does not destroy
	// the probe in this call.
	using Done = std::function<void(Outcome)>;

	// Starts the script over the master's connection to `target`.
	WindowListProbe(Children &children, const SshTarget &target, Done done);
	WindowListProbe(const WindowListProbe &) = delete;
	WindowListProbe &operator=(const WindowListProbe &) = delete;

private:
	void line(std::string text) override;
	void ended(std::string error_text, int exit_status) override;
	void finish(Outcome outcome);

	Done done_;
	bool finished_ = false;
	Timer deadline_;
	std::unique_ptr<LineCommand> command_;
};

} // namespace remote
