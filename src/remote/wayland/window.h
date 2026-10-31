#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>
#include "remote/wayland/app_session.h"
#include "remote/wayland/display.h"
#include "remote/wayland/events.h"
#include "remote/wayland/layout.h"
#include "remote/wayland/picture.h"
#include "remote/wayland/protocol.h"
#include "remote/wayland/shm_buffer.h"
#include "remote/wayland/surface_route.h"
#include "remote/wayland/types.h"

namespace remote::wl {

// What a toplevel is called, given before its first commit, which is when the compositor
// reads the app id and gives a restore at login its place: its title and app id, and its name
// in a session of the app (docs/intents/workspace/restore-at-login.md). A window with no
// session is named in none.
struct Identity {
	std::string_view title;
	std::string_view app_id;
	AppSession *session = nullptr;
	std::string_view name;
};

// An xdg toplevel showing one picture. The window is the size the compositor
// configures; the picture is drawn at its own density when that is the
// window's size, else scaled to fit it keeping its shape, with bars of the
// background colour beside it. A `screen` window always has black bars.
//
// The window maps with the first `show`. `events` is called from the main
// loop and may destroy the window.
class Window {
public:
	Window(Display &display, Role role, WindowEvents &events, const Identity &identity = {});
	~Window();
	Window(const Window &) = delete;
	Window &operator=(const Window &) = delete;

	void set_title(std::string_view title);
	void set_app_id(std::string_view app_id);
	// The colour of the bars, 0xRRGGBB; black until set.
	void set_background(std::uint32_t xrgb);
	void set_fullscreen(bool fullscreen);
	// Asks the compositor to minimize the window. The compositor un-minimizes
	// it by activating it, which `configure` tells.
	void set_minimized();
	// Asks the compositor to activate the window, which un-minimizes and
	// focuses it, citing `serial`, the serial of an input event the
	// compositor gave this client, and the display's surface that has the
	// keyboard: the compositor honours the request only while that surface
	// still has it, so a window that comes back never takes the keyboard from
	// another client. Nothing when the compositor offers no activation or no
	// surface of the display has the keyboard.
	void activate(std::uint32_t serial);
	// From now on the window is the picture's own size, whatever size the
	// compositor configured last, until it configures another.
	void keep_natural_size();
	// The icon the compositor shows for the window, in the sizes given; none
	// restores its default. False when the compositor offers no window icons
	// or the pictures could not be made.
	bool set_icon(std::span<const Icon> icons);

	// Shows `image`, drawn at `scale` (1 or 2): `damage` are the rectangles of
	// it, in its pixels, that changed since the last call. A picture of another
	// size or scale is taken whole. False when no buffer could be made.
	bool show(const Image &image, int scale, std::span<const Rect> damage);

	// Where the picture lies in the window now, for mapping window points to
	// the picture and back; empty before the first `show` is on screen.
	const Layout &layout() const { return layout_; }
	Role role() const { return role_; }

	// What a popup of this window hangs on.
	xdg_surface *xdg() const { return xdg_.get(); }

private:
	static const xdg_surface_listener surface_listener;
	static const xdg_toplevel_listener toplevel_listener;

	void configure_toplevel(Size size, const wl_array *states);
	void configure_surface(std::uint32_t serial);
	void present();
	void paint_background();

	struct TokenRequest;
	void token_done(const TokenRequest *request, const char *token);

	Display &display_;
	Role role_;
	WindowEvents &events_;
	SurfacePtr surface_; // the window: a colour at the window's size, the bars
	ViewportPtr viewport_;
	SurfacePtr picture_surface_; // the picture, a subsurface of the first
	ViewportPtr picture_viewport_;
	SubsurfacePtr subsurface_;
	SurfaceRoute surface_route_;
	SurfaceRoute picture_route_;
	Picture picture_;
	// Outlives the toplevel, whose last state the compositor then keeps
	ToplevelSessionPtr toplevel_session_;
	XdgSurfacePtr xdg_;
	ToplevelPtr toplevel_;
	DecorationPtr decoration_;
	std::unique_ptr<ShmBuffer> background_buffer_;
	std::vector<std::unique_ptr<ShmBuffer>> icon_buffers_;
	// Activation requests waiting for the compositor's token
	std::vector<std::unique_ptr<TokenRequest>> tokens_;

	std::uint32_t background_ = 0;
	bool background_painted_ = false;
	bool natural_ = false;
	Size compositor_size_; // the size of the configure in effect, kept or not
	Configure pending_;
	bool configured_ = false;
	Size configured_size_;
	Layout layout_;
	Size applied_window_; // the window size the viewport and geometry were last given
};

} // namespace remote::wl
