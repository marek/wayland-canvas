#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "remote/glib_async.h"
#include "remote/mac/scripts.h"
#include "remote/mac_shell.h"

namespace remote {

// What the Mac answered to a command that changes one of its windows.
class MacCommandsEvents {
public:
	virtual ~MacCommandsEvents() = default;
	// The raise asked for `window` was answered. It did not work when the Mac refused it and when
	// the command did not run.
	virtual void raise_answered(std::int64_t window, bool worked) = 0;
	// The close asked for `window` was answered; `reply.reason` is the Mac's when it refused, and
	// says the command did not run when it did not.
	virtual void close_answered(std::int64_t window, const mac::Reply &reply) = 0;
	// The same for the size asked for `window`.
	virtual void resize_answered(std::int64_t window, const mac::Reply &reply) = 0;
};

// Raises, closes and resizes the Mac's windows (docs/intents/apps/remote-desktops.md, Windows one
// by one): each is one script run on the Mac, whose one-line answer is read and told to `events`.
// An answer that comes after this object is gone is dropped.
class MacCommands {
public:
	// `runner` must outlive this object.
	MacCommands(MacRunner &runner, MacCommandsEvents &events);
	MacCommands(const MacCommands &) = delete;
	MacCommands &operator=(const MacCommands &) = delete;

	// Brings the window `window` of the app `pid` to the front, ahead of the other commands that
	// wait for the Mac. `wanted`, when given, is asked when the raise's turn comes: a raise it
	// says is not wanted any more is answered as one that did not work, and never runs.
	void raise(int pid, std::int64_t window, std::function<bool()> wanted = {});
	// Presses its close button.
	void close(int pid, std::int64_t window);
	// Sets its size, in points.
	void resize(int pid, std::int64_t window, int width, int height);

private:
	// Runs the command and tells `answered` what it said; a command that did not run says so.
	void run(const mac::Command &command, std::function<void(const mac::Reply &)> answered,
		MacRunOptions options = {});

	MacRunner &runner_;
	MacCommandsEvents &events_;
	Lifetime life_;
};

} // namespace remote
