#pragma once

#include <gio/gio.h>

#include <functional>
#include <string>

#include "core/handle.h"
#include "remote/glib_async.h"

namespace remote {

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
	// server, when that failed, or after a couple of seconds, whichever comes first.
	void send(std::string summary, std::string body, std::function<void()> done);

private:
	void call(GDBusConnection *bus, const std::string &summary, const std::string &body);
	void finish();

	Handle<GCancellable, g_object_unref> cancel_;
	Handle<GDBusConnection, g_object_unref> bus_;
	std::function<void()> done_;
	Timer timeout_;
	Lifetime life_;
};

} // namespace remote
