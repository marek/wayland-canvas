#include "remote/wayland/surface_route.h"
#include "remote/wayland/display.h"

namespace remote::wl {

namespace {

// Marks the surfaces that carry a route in their user data.
const char *const route_tag = "remote::wl::SurfaceRoute";

wl_proxy *proxy_of(wl_surface *surface) {
	return reinterpret_cast<wl_proxy *>(surface);
}

} // namespace

SurfaceRoute::SurfaceRoute(Display &display, wl_surface *surface, SurfaceEvents &events) :
	display_(display), surface_(surface), events_(events) {
	wl_proxy_set_tag(proxy_of(surface), &route_tag);
	wl_surface_set_user_data(surface, this);
}

SurfaceRoute::~SurfaceRoute() {
	display_.forget(this);
	wl_surface_set_user_data(surface_, nullptr);
}

SurfaceRoute *SurfaceRoute::of(wl_surface *surface) {
	if (surface == nullptr || wl_proxy_get_tag(proxy_of(surface)) != &route_tag) {
		return nullptr;
	}
	return static_cast<SurfaceRoute *>(wl_surface_get_user_data(surface));
}

} // namespace remote::wl
