#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include "remote/wayland/clipboard.h"
#include "remote/wayland/events.h"
#include "remote/wayland/protocol.h"
#include "remote/wayland/seat.h"
#include "remote/wayland/surface_route.h"
#include "remote/wayland/types.h"
#include "remote/wayland/wayland_source.h"

namespace remote::wl {

// The globals windows and popups are made from. Raw pointers owned by the
// Display, which outlives every window and popup.
struct Globals {
	wl_display *display = nullptr;
	wl_compositor *compositor = nullptr;
	wl_subcompositor *subcompositor = nullptr;
	wl_shm *shm = nullptr;
	xdg_wm_base *wm_base = nullptr;
	wl_seat *seat = nullptr;
	wp_viewporter *viewporter = nullptr;
	zxdg_decoration_manager_v1 *decorations = nullptr;
	wl_data_device_manager *data_devices = nullptr;
	xdg_toplevel_icon_manager_v1 *icons = nullptr; // null when the compositor offers none
	xdg_session_manager_v1 *sessions = nullptr; // null when the compositor offers none
	xdg_activation_v1 *activation = nullptr; // null when the compositor offers none
};

// The connection to the compositor, on the default glib main context, with the
// seat, the cursor and the clipboard. Windows and popups are made on it and
// must be destroyed before it is.
class Display {
public:
	// Connects to $WAYLAND_DISPLAY and binds what a window needs, else says what failed.
	static std::expected<std::unique_ptr<Display>, std::string> connect(DisplayEvents &events);
	~Display();
	Display(const Display &) = delete;
	Display &operator=(const Display &) = delete;

	const Globals &globals() const { return globals_; }
	// Used by SurfaceRoute: the seat stops telling a route that is gone.
	void forget(const SurfaceRoute *route);

	// The pointer's image over every surface of the display. A cursor of no
	// size hides it; until one is set the compositor's own shows.
	void set_cursor(const Cursor &cursor);
	// The serial of the latest input event the compositor gave this client:
	// what an activation request cites. 0 before any.
	std::uint32_t last_serial() const;
	// The surface of this display that has the keyboard, null when none has it.
	wl_surface *keyboard_surface() const;
	// The serial of the latest pointer button press, which a popup's grab
	// names, when the press came within `within` of now; 0 when it did not or
	// there was none.
	std::uint32_t recent_press_serial(std::chrono::milliseconds within) const;

	// Makes `text` the selection. Called while one of the display's windows
	// has the keyboard, which is what the compositor wants of a client that
	// sets one.
	void own_clipboard(std::string text);
	bool owns_clipboard() const { return clipboard_->owns(); }
	// Hands `done` the text of the selection, or nothing when it offers none
	// or could not be read in time. `done` is called once, possibly before
	// this returns, and only while the display lives.
	void read_clipboard(std::function<void(std::optional<std::string>)> done);

private:
	explicit Display(wl_display *display);

	static const wl_registry_listener registry_listener;
	static const xdg_wm_base_listener wm_base_listener;
	struct DisplayDeleter {
		void operator()(wl_display *display) const { wl_display_disconnect(display); }
	};

	void bind(std::uint32_t name, std::string_view interface, std::uint32_t version);
	std::string missing() const;

	std::unique_ptr<wl_display, DisplayDeleter> display_;
	RegistryPtr registry_;
	CompositorPtr compositor_;
	SubcompositorPtr subcompositor_;
	ShmPtr shm_;
	WmBasePtr wm_base_;
	SeatPtr seat_handle_;
	ViewporterPtr viewporter_;
	DecorationManagerPtr decorations_;
	DataDeviceManagerPtr data_devices_;
	IconManagerPtr icons_;
	SessionManagerPtr sessions_;
	ActivationPtr activation_;
	Globals globals_;
	std::unique_ptr<Seat> seat_;
	std::unique_ptr<Clipboard> clipboard_;
	std::unique_ptr<WaylandSource> source_;
};

} // namespace remote::wl
