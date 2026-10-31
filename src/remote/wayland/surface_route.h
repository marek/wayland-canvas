#pragma once

#include "remote/wayland/events.h"
#include "remote/wayland/protocol.h"

namespace remote::wl {

class Display;

// Ties a wl_surface to the events of the window or popup it belongs to, so the
// seat can tell which one an input event is for. A window has more than one
// surface; `offset` is where this surface's corner lies in the window, so that
// every coordinate a callback gets is the window's own.
class SurfaceRoute {
public:
	SurfaceRoute(Display &display, wl_surface *surface, SurfaceEvents &events);
	~SurfaceRoute();
	SurfaceRoute(const SurfaceRoute &) = delete;
	SurfaceRoute &operator=(const SurfaceRoute &) = delete;

	// Null for a surface that is not one of the display's windows.
	static SurfaceRoute *of(wl_surface *surface);

	SurfaceEvents &events() const { return events_; }
	wl_surface *surface() const { return surface_; }

	Point offset;

private:
	Display &display_;
	wl_surface *surface_;
	SurfaceEvents &events_;
};

} // namespace remote::wl
