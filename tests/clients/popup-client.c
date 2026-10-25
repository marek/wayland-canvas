// A window with a popup for the scenarios: one xdg toplevel, titled
// "popup-host", and a solid xdg popup that SIGUSR1 opens below its middle and
// the next SIGUSR1 closes again. It binds every wl_output, so it is told which
// outputs the popup is on. Prints MAPPED when the window has a buffer and, for
// the popup, POPUP CONFIGURE <x> <y> <w> <h> (relative to the window),
// POPUP SCALE <n> (every preferred buffer scale it is told), POPUP ENTER
// <output> and POPUP LEAVE <output>, POPUP DONE when the compositor dismisses
// it, POPUP CLOSED when it closed it itself. SIGTERM ends it.
#define _GNU_SOURCE
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include "client-common.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-window.h"

enum { window_width = 400, window_height = 240 };
// The popup hangs below the anchor, centred on it; the scenario puts the
// window so that this straddles the edge between two outputs.
enum { anchor_x = 220, anchor_y = 40, anchor_width = 120, anchor_height = 20 };
enum { popup_width = 160, popup_height = 100 };
static const uint32_t popup_colour = 0xffcc3333;

#define MAX_OUTPUTS 8

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decorations;
static struct window window;

static struct {
	struct wl_output *output;
	char name[32];
} outputs[MAX_OUTPUTS];
static int output_count;

static struct wl_surface *popup_surface;
static struct xdg_surface *popup_xdg;
static struct xdg_popup *popup;

static volatile sig_atomic_t quit_now;
static volatile sig_atomic_t toggle;

static const char *name_of(struct wl_output *output) {
	for (int i = 0; i < output_count; i++) {
		if (outputs[i].output == output) {
			return outputs[i].name;
		}
	}
	return "?";
}

static void output_geometry(void *data, struct wl_output *o, int32_t x, int32_t y,
		int32_t pw, int32_t ph, int32_t subpixel, const char *make,
		const char *model, int32_t transform) {}

static void output_mode(void *data, struct wl_output *o, uint32_t flags, int32_t w,
		int32_t h, int32_t refresh) {}

static void output_done(void *data, struct wl_output *o) {}

static void output_scale(void *data, struct wl_output *o, int32_t factor) {}

static void output_name(void *data, struct wl_output *o, const char *name) {
	for (int i = 0; i < output_count; i++) {
		if (outputs[i].output == o) {
			snprintf(outputs[i].name, sizeof outputs[i].name, "%s", name);
		}
	}
}

static void output_description(void *data, struct wl_output *o,
		const char *description) {}

static const struct wl_output_listener output_listener = {
	.geometry = output_geometry,
	.mode = output_mode,
	.done = output_done,
	.scale = output_scale,
	.name = output_name,
	.description = output_description,
};

static void surface_enter(void *data, struct wl_surface *s, struct wl_output *o) {
	say("POPUP ENTER %s\n", name_of(o));
}

static void surface_leave(void *data, struct wl_surface *s, struct wl_output *o) {
	say("POPUP LEAVE %s\n", name_of(o));
}

static void surface_preferred_scale(void *data, struct wl_surface *s, int32_t factor) {
	say("POPUP SCALE %d\n", factor);
}

static void surface_preferred_transform(void *data, struct wl_surface *s,
		uint32_t transform) {}

static const struct wl_surface_listener surface_listener = {
	.enter = surface_enter,
	.leave = surface_leave,
	.preferred_buffer_scale = surface_preferred_scale,
	.preferred_buffer_transform = surface_preferred_transform,
};

static void popup_surface_configure(void *data, struct xdg_surface *xdg,
		uint32_t serial) {
	xdg_surface_ack_configure(xdg, serial);
	draw_solid(shm, popup_surface, popup_width, popup_height, popup_colour);
}

static const struct xdg_surface_listener popup_surface_listener = {
	.configure = popup_surface_configure,
};

static void popup_configure(void *data, struct xdg_popup *p, int32_t x, int32_t y,
		int32_t width, int32_t height) {
	say("POPUP CONFIGURE %d %d %d %d\n", x, y, width, height);
}

static void popup_close(void);

static void popup_done(void *data, struct xdg_popup *p) {
	say("POPUP DONE\n");
	popup_close();
}

static void popup_repositioned(void *data, struct xdg_popup *p, uint32_t token) {}

static const struct xdg_popup_listener popup_listener = {
	.configure = popup_configure,
	.popup_done = popup_done,
	.repositioned = popup_repositioned,
};

static void popup_open(void) {
	struct xdg_positioner *positioner = xdg_wm_base_create_positioner(wm_base);
	xdg_positioner_set_size(positioner, popup_width, popup_height);
	xdg_positioner_set_anchor_rect(positioner, anchor_x, anchor_y, anchor_width,
		anchor_height);
	xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_BOTTOM);
	xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM);
	popup_surface = wl_compositor_create_surface(compositor);
	wl_surface_add_listener(popup_surface, &surface_listener, NULL);
	popup_xdg = xdg_wm_base_get_xdg_surface(wm_base, popup_surface);
	xdg_surface_add_listener(popup_xdg, &popup_surface_listener, NULL);
	popup = xdg_surface_get_popup(popup_xdg, window.xdg, positioner);
	xdg_popup_add_listener(popup, &popup_listener, NULL);
	xdg_positioner_destroy(positioner);
	wl_surface_commit(popup_surface);
}

static void popup_close(void) {
	if (popup == NULL) {
		return;
	}
	xdg_popup_destroy(popup);
	xdg_surface_destroy(popup_xdg);
	wl_surface_destroy(popup_surface);
	popup = NULL;
	popup_xdg = NULL;
	popup_surface = NULL;
}

static void registry_global(void *data, struct wl_registry *registry,
		uint32_t name, const char *interface, uint32_t version) {
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface,
			version < 6 ? version : 6);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(wm_base, &window_wm_base_listener, NULL);
	} else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0) {
		decorations = wl_registry_bind(registry, name,
			&zxdg_decoration_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0
			&& output_count < MAX_OUTPUTS) {
		struct wl_output *output = wl_registry_bind(registry, name,
			&wl_output_interface, version < 4 ? version : 4);
		outputs[output_count].output = output;
		snprintf(outputs[output_count].name, sizeof outputs[0].name, "?");
		output_count++;
		wl_output_add_listener(output, &output_listener, NULL);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
		uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static void handle_sigterm(int signal) {
	quit_now = 1;
}

static void handle_sigusr1(int signal) {
	toggle = 1;
}

static void window_mapped(struct window *w) {
	say("MAPPED\n");
}

int main(void) {
	display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "popup-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display); // the outputs' names
	if (compositor == NULL || shm == NULL || wm_base == NULL) {
		fprintf(stderr, "popup-client: the compositor lacks wl_compositor, wl_shm "
			"or xdg_wm_base\n");
		return 2;
	}
	window.on_map = window_mapped;
	window_open(&window, compositor, wm_base, shm, decorations, "popup-host",
		window_width, window_height, 0xff3366cc);
	wl_display_flush(display);

	signal(SIGTERM, handle_sigterm);
	signal(SIGUSR1, handle_sigusr1);
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!quit_now) {
		if (toggle) {
			toggle = 0;
			if (popup != NULL) {
				popup_close();
				say("POPUP CLOSED\n");
			} else if (window.mapped) {
				popup_open();
			}
		}
		wl_display_flush(display);
		if (poll(&pfd, 1, 100) > 0 && (pfd.revents & POLLIN)) {
			if (wl_display_dispatch(display) == -1) {
				return 0;
			}
		} else {
			wl_display_dispatch_pending(display);
		}
	}
	return 0;
}
