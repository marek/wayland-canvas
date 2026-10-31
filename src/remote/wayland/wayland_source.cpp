#include "remote/wayland/wayland_source.h"
#include <cerrno>
#include <cstring>
#include <format>

namespace remote::wl {

struct WaylandSource::Glue {
	GSource base;
	WaylandSource *owner;
};

const GSourceFuncs WaylandSource::funcs = {
	.prepare = [](GSource *source, gint *timeout) -> gboolean {
		*timeout = -1;
		return reinterpret_cast<Glue *>(source)->owner->prepare();
	},
	.check = [](GSource *source) -> gboolean {
		return reinterpret_cast<Glue *>(source)->owner->check();
	},
	.dispatch = [](GSource *source, GSourceFunc, gpointer) -> gboolean {
		return reinterpret_cast<Glue *>(source)->owner->dispatch();
	},
};

WaylandSource::WaylandSource(wl_display *display, std::function<void()> batch_done,
		std::function<void(std::string)> lost) :
	display_(display), batch_done_(std::move(batch_done)), lost_(std::move(lost)) {
	source_ = g_source_new(const_cast<GSourceFuncs *>(&funcs), sizeof(Glue));
	reinterpret_cast<Glue *>(source_)->owner = this;
	fd_tag_ = g_source_add_unix_fd(source_, wl_display_get_fd(display),
		static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP));
	g_source_attach(source_, nullptr);
}

WaylandSource::~WaylandSource() {
	if (reading_) {
		wl_display_cancel_read(display_);
	}
	g_source_destroy(source_);
	g_source_unref(source_);
}

std::string WaylandSource::reason() const {
	int error = wl_display_get_error(display_);
	if (error == EPROTO) {
		const wl_interface *interface = nullptr;
		std::uint32_t id = 0;
		std::uint32_t code = wl_display_get_protocol_error(display_, &interface, &id);
		return std::format("the compositor ended the connection over a protocol error ({} #{}, code {})",
			interface != nullptr ? interface->name : "unknown", id, code);
	}
	if (error == 0) {
		error = errno;
	}
	if (error == EPIPE || error == ECONNRESET) {
		return "the compositor closed the connection";
	}
	return std::format("the connection to the compositor failed: {}", std::strerror(error));
}

// Dispatches what has been read, then lets the display's own objects see the batch end.
bool WaylandSource::dispatch_pending() {
	if (wl_display_dispatch_pending(display_) < 0) {
		failed_ = true;
		return false;
	}
	batch_done_();
	return true;
}

void WaylandSource::flush() {
	if (wl_display_flush(display_) < 0 && errno != EAGAIN) {
		failed_ = true;
	}
}

bool WaylandSource::prepare() {
	if (failed_) {
		return true;
	}
	// Events already queued come first: the display only lets one read when none are.
	while (wl_display_prepare_read(display_) != 0) {
		if (!dispatch_pending()) {
			return true;
		}
	}
	reading_ = true;
	int flushed = wl_display_flush(display_);
	if (flushed < 0 && errno != EAGAIN) {
		wl_display_cancel_read(display_);
		reading_ = false;
		failed_ = true;
		return true;
	}
	// A socket too full to take the requests is waited on for writing as well.
	const auto events = static_cast<GIOCondition>(G_IO_IN | G_IO_ERR | G_IO_HUP | (flushed < 0 ? G_IO_OUT : 0));
	// g_source_modify_unix_fd wakes the context on every call, mask unchanged
	// or not: calling it every prepare would spin the loop at full speed.
	if (events != watched_events_) {
		g_source_modify_unix_fd(source_, fd_tag_, events);
		watched_events_ = events;
	}
	return false;
}

bool WaylandSource::check() {
	if (failed_) {
		return true;
	}
	if (!reading_) {
		return false;
	}
	reading_ = false;
	GIOCondition ready = g_source_query_unix_fd(source_, fd_tag_);
	if ((ready & (G_IO_IN | G_IO_ERR | G_IO_HUP)) == 0) {
		wl_display_cancel_read(display_);
		return (ready & G_IO_OUT) != 0;
	}
	if (wl_display_read_events(display_) < 0) {
		failed_ = true;
	}
	return true;
}

bool WaylandSource::dispatch() {
	if (!failed_) {
		dispatch_pending();
	}
	if (!failed_) {
		flush();
	}
	if (!failed_) {
		return G_SOURCE_CONTINUE;
	}
	// The report may destroy this source: nothing here touches it afterwards.
	std::function<void(std::string)> lost = std::move(lost_);
	std::string why = reason();
	g_source_destroy(source_);
	lost(std::move(why));
	return G_SOURCE_REMOVE;
}

} // namespace remote::wl
