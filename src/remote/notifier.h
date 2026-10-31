#pragma once

#include <gio/gio.h>

#include <functional>
#include <list>
#include <string>
#include <string_view>

#include "core/handle.h"
#include "remote/glib_async.h"

namespace remote {

// The arguments of the Notify call that shows `summary` and `body`, as a floating GVariant, with
// the text prepared as send() says.
GVariant *notify_arguments(std::string_view summary, std::string_view body);

// Tells the user something through org.freedesktop.Notifications, on the session bus. It is
// asynchronous and never waits for an answer a user gives: no bus and no notification server are
// no error, the notification is simply not shown.
class Notifier {
public:
	Notifier();
	// A notification still being sent is dropped and its `done` never runs.
	~Notifier();
	Notifier(const Notifier &) = delete;
	Notifier &operator=(const Notifier &) = delete;

	// Sends one notification. `done` runs once, from the main loop, when it has been handed to the
	// server, when that failed, or after a couple of seconds, whichever comes first. Sends may
	// overlap: each has its own `done`. `body` is plain text: it goes out with & < > escaped, as the
	// server reads a body as markup. Text that is not valid UTF-8 goes out with its invalid bytes
	// replaced.
	void send(std::string summary, std::string body, std::function<void()> done);

private:
	// One notification on its way.
	struct Send {
		std::function<void()> done;
		Timer timeout;
		Handle<GDBusConnection, g_object_unref> bus;
		bool finished = false;
	};

	void call(Send &send, const std::string &summary, const std::string &body);
	void finish(Send &send);

	Handle<GCancellable, g_object_unref> cancel_;
	// The finished ones go at the next send: a timeout runs inside its own Timer
	std::list<Send> sending_;
	Lifetime life_;
};

} // namespace remote
