#pragma once

#include <functional>
#include <string>
#include <glib.h>
#include <wayland-client.h>

namespace remote::wl {

// A display's connection on the default glib main context.
//
// Every iteration of the loop reads the events that came, dispatches them and
// flushes the requests made; a full socket is waited on for writing.
class WaylandSource {
public:
	// `batch_done` is called after each batch of dispatched events, `lost`
	// once when the connection fails, with a sentence saying why; after it
	// the source is gone and `lost` may destroy it.
	WaylandSource(wl_display *display, std::function<void()> batch_done,
		std::function<void(std::string)> lost);
	~WaylandSource();
	WaylandSource(const WaylandSource &) = delete;
	WaylandSource &operator=(const WaylandSource &) = delete;

private:
	struct Glue;
	static const GSourceFuncs funcs;

	bool prepare();
	bool check();
	bool dispatch();
	bool dispatch_pending();
	void flush();
	std::string reason() const;

	wl_display *display_;
	std::function<void()> batch_done_;
	std::function<void(std::string)> lost_;
	GSource *source_ = nullptr;
	gpointer fd_tag_ = nullptr;
	// Set only when it differs from this: g_source_modify_unix_fd wakes the
	// context on every call regardless, so calling it with an unchanged mask
	// every prepare spins the loop at full speed for no reason.
	GIOCondition watched_events_{};
	bool reading_ = false;
	bool failed_ = false;
};

} // namespace remote::wl
