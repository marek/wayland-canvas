#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

#include "core/handle.h"
#include "remote/glib_async.h"

namespace remote {

// Whether the compositor says its session is ending, read from its control socket as the state's
// `ending` (docs/intents/platform/ipc.md): the one fact that tells a window asked to close by a
// log out from one the user closed. Any client of the socket can read it.
class EndingProbe {
public:
	// Called once, from the main loop, never before ask() returns: whether the session is ending.
	// False too when the socket cannot be reached, says nothing of it or is slow: a close is a close.
	using Answer = std::function<void(bool ending)>;

	// `socket_path` is the control socket; empty when there is none.
	explicit EndingProbe(std::string socket_path);
	// The asks under way are dropped and their answers never run.
	~EndingProbe();
	EndingProbe(const EndingProbe &) = delete;
	EndingProbe &operator=(const EndingProbe &) = delete;

	void ask(Answer answer);

private:
	std::string socket_path_;
	Handle<GCancellable, g_object_unref> cancel_;
	Lifetime life_;
};

} // namespace remote
