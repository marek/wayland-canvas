#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>
#include <vector>

#include "core/handle.h"
#include "remote/glib_async.h"

namespace remote {

using SubprocessPtr = Handle<GSubprocess, g_object_unref>;

// Every program the session starts: the ssh master, its tunnel and the commands over it. Each
// dies with this process, killed by the kernel however the process goes, and end_all() asks them
// to end together and says when none is left, so the session never leaves one behind.
class Children {
public:
	Children() = default;
	Children(const Children &) = delete;
	Children &operator=(const Children &) = delete;

	// Starts `argv`, its program found along $PATH. Null, with `why` set, when it cannot be
	// started, or once end_all() has been called.
	SubprocessPtr start(const std::vector<std::string> &argv, GSubprocessFlags flags,
		std::string &why);

	// SIGTERM to every child, SIGKILL after `grace_ms` to those still running; `done` runs once,
	// from the main loop, when none is left.
	void end_all(unsigned grace_ms, std::function<void()> done);

private:
	void exited(const GSubprocess *child);
	void check_done();

	std::vector<SubprocessPtr> running_;
	std::function<void()> done_;
	bool ending_ = false;
	Timer grace_;
	Timer settle_;
	Lifetime life_;
};

} // namespace remote
