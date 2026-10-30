// A solid-colour xdg toplevel for the scenarios' test clients: opened with
// window_open(), drawn at the size the compositor configures it to (its own
// size when it leaves the choice to the client), told apart by its title.
// Needs client-common.h, xdg-shell and the xdg-decoration protocol headers
// included first.
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <wayland-client.h>

struct window {
	struct wl_surface *surface;
	struct xdg_surface *xdg;
	struct xdg_toplevel *toplevel;
	struct zxdg_toplevel_decoration_v1 *decoration;
	struct wl_shm *shm;
	int width, height; // the size last drawn
	int wanted_width, wanted_height; // what the last configure asked for, 0: the client's choice
	uint32_t colour;
	int mapped; // a buffer has been committed
	int closed; // the compositor asked it to close, and it is gone
	// Set before window_open to hold the window's first buffer back: the
	// initial commit goes out at once, so the compositor knows the window
	// and configures it, the configure is acknowledged, and no buffer
	// follows, as from a client slow to draw its first frame, until
	// window_release().
	int hold_first_buffer;
	int held; // a configure came while the buffer was held back
	// Set before the first commit when not NULL; NULL leaves the window with
	// no app id.
	const char *app_id;
	// Called by window_open when the toplevel is made, before its first
	// commit: what a client asks of a window before it maps.
	void (*before_commit)(struct window *window);
	// Called once, when the window first has a buffer.
	void (*on_map)(struct window *window);
	void *data;
};

static void window_draw(struct window *window) {
	if (window->wanted_width > 0 && window->wanted_height > 0) {
		window->width = window->wanted_width;
		window->height = window->wanted_height;
	}
	draw_solid(window->shm, window->surface, window->width, window->height,
		window->colour);
}

// Draws the window and, the first time, tells the client it has mapped.
static void window_show(struct window *window) {
	window_draw(window);
	if (!window->mapped) {
		window->mapped = 1;
		if (window->on_map != NULL) {
			window->on_map(window);
		}
	}
}

static void window_surface_configure(void *data, struct xdg_surface *xdg,
		uint32_t serial) {
	struct window *window = data;
	xdg_surface_ack_configure(xdg, serial);
	if (window->hold_first_buffer && !window->mapped) {
		window->held = 1;
		return;
	}
	window_show(window);
}

// Ends the hold of the first buffer: a window whose configure came while it
// was held draws now and maps, one not yet configured draws with its
// configure.
static inline void window_release(struct window *window) {
	window->hold_first_buffer = 0;
	if (window->held) {
		window->held = 0;
		window_show(window);
	}
}

static const struct xdg_surface_listener window_surface_listener = {
	.configure = window_surface_configure,
};

static void window_toplevel_configure(void *data,
		struct xdg_toplevel *toplevel, int32_t width, int32_t height,
		struct wl_array *states) {
	struct window *window = data;
	window->wanted_width = width;
	window->wanted_height = height;
}

// A close request ends the window: it is taken off the screen, as an
// application that quits its window does. Closing the last one leaves the
// client running.
static void window_toplevel_close(void *data, struct xdg_toplevel *toplevel) {
	struct window *window = data;
	window->closed = 1;
	window->mapped = 0;
	if (window->decoration != NULL) {
		zxdg_toplevel_decoration_v1_destroy(window->decoration);
		window->decoration = NULL;
	}
	xdg_toplevel_destroy(window->toplevel);
	xdg_surface_destroy(window->xdg);
	wl_surface_destroy(window->surface);
	window->toplevel = NULL;
	window->xdg = NULL;
	window->surface = NULL;
}

static const struct xdg_toplevel_listener window_toplevel_listener = {
	.configure = window_toplevel_configure,
	.close = window_toplevel_close,
};

// Answers the compositor's pings so it never takes the client for stuck.
static void window_wm_base_ping(void *data, struct xdg_wm_base *wm_base,
		uint32_t serial) {
	xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener window_wm_base_listener = {
	.ping = window_wm_base_ping,
};

// Makes the toplevel and commits it; it maps with the compositor's first
// configure. `decorations` may be NULL.
static void window_open(struct window *window, struct wl_compositor *compositor,
		struct xdg_wm_base *wm_base, struct wl_shm *shm,
		struct zxdg_decoration_manager_v1 *decorations, const char *title,
		int width, int height, uint32_t colour) {
	window->shm = shm;
	window->width = width;
	window->height = height;
	window->colour = colour;
	window->surface = wl_compositor_create_surface(compositor);
	window->xdg = xdg_wm_base_get_xdg_surface(wm_base, window->surface);
	xdg_surface_add_listener(window->xdg, &window_surface_listener, window);
	window->toplevel = xdg_surface_get_toplevel(window->xdg);
	xdg_toplevel_add_listener(window->toplevel, &window_toplevel_listener, window);
	xdg_toplevel_set_title(window->toplevel, title);
	if (window->app_id != NULL) {
		xdg_toplevel_set_app_id(window->toplevel, window->app_id);
	}
	if (decorations != NULL) {
		window->decoration = zxdg_decoration_manager_v1_get_toplevel_decoration(
			decorations, window->toplevel);
		zxdg_toplevel_decoration_v1_set_mode(window->decoration,
			ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
	if (window->before_commit != NULL) {
		window->before_commit(window);
	}
	wl_surface_commit(window->surface);
}
