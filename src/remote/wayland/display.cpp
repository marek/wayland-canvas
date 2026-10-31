#include "remote/wayland/display.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <format>

namespace remote::wl {

namespace {

// The versions bound: the newest this client uses, and the oldest it needs.
constexpr std::uint32_t compositor_version = 4; // wl_surface.damage_buffer
constexpr std::uint32_t seat_version = 9; // wl_pointer.frame, axis_value120
constexpr std::uint32_t seat_oldest = 5;
constexpr std::uint32_t wm_base_version = 5;
constexpr std::uint32_t data_device_manager_version = 3;
constexpr std::uint32_t data_device_manager_oldest = 2; // wl_data_device.release

template <typename T>
T *bind_global(wl_registry *registry, std::uint32_t name, const wl_interface &interface,
		std::uint32_t version, std::uint32_t wanted) {
	return static_cast<T *>(wl_registry_bind(registry, name, &interface, std::min(version, wanted)));
}

} // namespace

const wl_registry_listener Display::registry_listener = {
	.global = [](void *data, wl_registry *, std::uint32_t name, const char *interface,
				 std::uint32_t version) {
		static_cast<Display *>(data)->bind(name, interface, version);
	},
	.global_remove = [](void *, wl_registry *, std::uint32_t) {},
};

const xdg_wm_base_listener Display::wm_base_listener = {
	.ping = [](void *, xdg_wm_base *wm_base, std::uint32_t serial) {
		xdg_wm_base_pong(wm_base, serial);
	},
};

Display::Display(wl_display *display) : display_(display) {
}

Display::~Display() = default;

void Display::bind(std::uint32_t name, std::string_view interface, std::uint32_t version) {
	wl_registry *registry = registry_.get();
	if (interface == wl_compositor_interface.name && version >= compositor_version) {
		compositor_.reset(bind_global<wl_compositor>(registry, name, wl_compositor_interface, version,
			compositor_version));
	} else if (interface == wl_subcompositor_interface.name) {
		subcompositor_.reset(bind_global<wl_subcompositor>(registry, name, wl_subcompositor_interface,
			version, 1));
	} else if (interface == wl_shm_interface.name) {
		shm_.reset(bind_global<wl_shm>(registry, name, wl_shm_interface, version, 1));
	} else if (interface == xdg_wm_base_interface.name) {
		wm_base_.reset(bind_global<xdg_wm_base>(registry, name, xdg_wm_base_interface, version,
			wm_base_version));
		xdg_wm_base_add_listener(wm_base_.get(), &wm_base_listener, this);
	} else if (interface == wl_seat_interface.name && version >= seat_oldest) {
		seat_handle_.reset(bind_global<wl_seat>(registry, name, wl_seat_interface, version, seat_version));
	} else if (interface == wp_viewporter_interface.name) {
		viewporter_.reset(bind_global<wp_viewporter>(registry, name, wp_viewporter_interface, version, 1));
	} else if (interface == zxdg_decoration_manager_v1_interface.name) {
		decorations_.reset(bind_global<zxdg_decoration_manager_v1>(registry, name,
			zxdg_decoration_manager_v1_interface, version, 1));
	} else if (interface == wl_data_device_manager_interface.name
			&& version >= data_device_manager_oldest) {
		data_devices_.reset(bind_global<wl_data_device_manager>(registry, name,
			wl_data_device_manager_interface, version, data_device_manager_version));
	} else if (interface == xdg_toplevel_icon_manager_v1_interface.name) {
		icons_.reset(bind_global<xdg_toplevel_icon_manager_v1>(registry, name,
			xdg_toplevel_icon_manager_v1_interface, version, 1));
	} else if (interface == xdg_session_manager_v1_interface.name) {
		sessions_.reset(bind_global<xdg_session_manager_v1>(registry, name,
			xdg_session_manager_v1_interface, version, 1));
	} else if (interface == xdg_activation_v1_interface.name) {
		activation_.reset(bind_global<xdg_activation_v1>(registry, name, xdg_activation_v1_interface,
			version, 1));
	}
}

// The globals a window cannot do without that the compositor did not offer.
std::string Display::missing() const {
	std::string names;
	auto need = [&names](bool found, const char *interface) {
		if (!found) {
			names += std::format("{}{}", names.empty() ? "" : ", ", interface);
		}
	};
	need(compositor_ != nullptr, "wl_compositor (version 4)");
	need(subcompositor_ != nullptr, "wl_subcompositor");
	need(shm_ != nullptr, "wl_shm");
	need(wm_base_ != nullptr, "xdg_wm_base");
	need(seat_handle_ != nullptr, "wl_seat (version 5)");
	need(viewporter_ != nullptr, "wp_viewporter");
	need(decorations_ != nullptr, "zxdg_decoration_manager_v1");
	need(data_devices_ != nullptr, "wl_data_device_manager (version 2)");
	return names;
}

std::expected<std::unique_ptr<Display>, std::string> Display::connect(DisplayEvents &events) {
	wl_display *connection = wl_display_connect(nullptr);
	if (connection == nullptr) {
		const char *name = std::getenv("WAYLAND_DISPLAY");
		return std::unexpected(std::format("cannot connect to the Wayland display '{}': {}",
			name != nullptr ? name : "wayland-0", std::strerror(errno)));
	}
	std::unique_ptr<Display> display(new Display(connection));
	display->registry_.reset(wl_display_get_registry(connection));
	wl_registry_add_listener(display->registry_.get(), &registry_listener, display.get());
	if (wl_display_roundtrip(connection) < 0) {
		return std::unexpected("the compositor did not answer the registry request");
	}
	std::string absent = display->missing();
	if (!absent.empty()) {
		return std::unexpected(std::format("the compositor does not offer {}", absent));
	}
	display->globals_ = {
		.display = connection,
		.compositor = display->compositor_.get(),
		.subcompositor = display->subcompositor_.get(),
		.shm = display->shm_.get(),
		.wm_base = display->wm_base_.get(),
		.seat = display->seat_handle_.get(),
		.viewporter = display->viewporter_.get(),
		.decorations = display->decorations_.get(),
		.data_devices = display->data_devices_.get(),
		.icons = display->icons_.get(),
		.sessions = display->sessions_.get(),
		.activation = display->activation_.get(),
	};
	display->seat_ = std::make_unique<Seat>(display->globals_, events);
	display->clipboard_ = std::make_unique<Clipboard>(display->globals_, events);
	// The seat's capabilities and the first selection come with this one.
	if (wl_display_roundtrip(connection) < 0) {
		return std::unexpected("the compositor did not answer the seat request");
	}
	Seat *seat = display->seat_.get();
	display->source_ = std::make_unique<WaylandSource>(connection, [seat] { seat->batch_done(); },
		[&events](std::string why) { events.connection_lost(std::move(why)); });
	return display;
}

void Display::forget(const SurfaceRoute *route) {
	if (seat_ != nullptr) {
		seat_->forget(route);
	}
}

void Display::set_cursor(const Cursor &cursor) {
	seat_->set_cursor(cursor);
}

std::uint32_t Display::last_serial() const {
	return seat_->last_serial();
}

wl_surface *Display::keyboard_surface() const {
	return seat_->keyboard_surface();
}

std::uint32_t Display::recent_press_serial(std::chrono::milliseconds within) const {
	return seat_->recent_press_serial(within);
}

void Display::own_clipboard(std::string text) {
	clipboard_->own(std::move(text), seat_->last_serial());
}

void Display::read_clipboard(std::function<void(std::optional<std::string>)> done) {
	clipboard_->read(std::move(done));
}

} // namespace remote::wl
