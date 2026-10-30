#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

#include "core/handle.h"
#include "remote/account.h"
#include "remote/glib_async.h"

namespace remote {

// Whether something answers on a TCP port: a connect that is closed again the moment it is made.
class PortProbe {
public:
	// Called once, from the main loop, never before run() returns: empty when the port answered,
	// else the words the connect failed with.
	using Done = std::function<void(std::string failure)>;

	PortProbe();
	// A connect under way is cancelled and its callback never runs.
	~PortProbe();
	PortProbe(const PortProbe &) = delete;
	PortProbe &operator=(const PortProbe &) = delete;

	void run(const Endpoint &endpoint, Done done);

private:
	Handle<GCancellable, g_object_unref> cancel_;
	Lifetime life_;
};

} // namespace remote
