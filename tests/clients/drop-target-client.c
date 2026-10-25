// The drop half of the drag-and-drop scenario: one window, titled
// "drop-target", that accepts a "text/plain" offer when a drag enters it,
// copies it on the drop and writes down what it received. Prints MAPPED,
// ENTER <x>,<y> and MOTION <x>,<y> (surface-local), LEAVE, DROP and
// DROPPED <text>. SIGTERM ends it.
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

static const char wanted_mime[] = "text/plain";

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decorations;
static struct wl_seat *seat;
static struct wl_data_device_manager *manager;
static struct wl_data_device *device;
static struct wl_data_offer *offer; // the drag now over the window
static struct window window;
static volatile sig_atomic_t quit_now;

static void offer_offered(void *data, struct wl_data_offer *o, const char *mime) {
	say("OFFERED %s\n", mime);
}

static void offer_source_actions(void *data, struct wl_data_offer *o, uint32_t actions) {}

static void offer_action(void *data, struct wl_data_offer *o, uint32_t action) {}

static const struct wl_data_offer_listener offer_listener = {
	.offer = offer_offered,
	.source_actions = offer_source_actions,
	.action = offer_action,
};

static void device_data_offer(void *data, struct wl_data_device *d,
		struct wl_data_offer *o) {
	wl_data_offer_add_listener(o, &offer_listener, NULL);
}

static void device_enter(void *data, struct wl_data_device *d, uint32_t serial,
		struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y,
		struct wl_data_offer *o) {
	offer = o;
	if (offer != NULL) {
		wl_data_offer_accept(offer, serial, wanted_mime);
		wl_data_offer_set_actions(offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY,
			WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
	}
	say("ENTER %d,%d\n", wl_fixed_to_int(x), wl_fixed_to_int(y));
}

static void device_leave(void *data, struct wl_data_device *d) {
	say("LEAVE\n");
	if (offer != NULL) {
		wl_data_offer_destroy(offer);
		offer = NULL;
	}
}

static void device_motion(void *data, struct wl_data_device *d, uint32_t time,
		wl_fixed_t x, wl_fixed_t y) {
	say("MOTION %d,%d\n", wl_fixed_to_int(x), wl_fixed_to_int(y));
}

// The drop: asks for the text, reads it to the end, tells the source it is done.
static void device_drop(void *data, struct wl_data_device *d) {
	say("DROP\n");
	if (offer == NULL) {
		return;
	}
	int fds[2];
	if (pipe(fds) < 0) {
		return;
	}
	wl_data_offer_receive(offer, wanted_mime, fds[1]);
	close(fds[1]);
	wl_display_flush(display);
	char text[256];
	size_t length = 0;
	ssize_t got;
	while (length < sizeof text - 1
			&& (got = read(fds[0], text + length, sizeof text - 1 - length)) > 0) {
		length += (size_t)got;
	}
	close(fds[0]);
	text[length] = '\0';
	say("DROPPED %s\n", text);
	wl_data_offer_finish(offer);
	wl_data_offer_destroy(offer);
	offer = NULL;
}

static void device_selection(void *data, struct wl_data_device *d,
		struct wl_data_offer *o) {
	if (o != NULL) {
		wl_data_offer_destroy(o);
	}
}

static const struct wl_data_device_listener device_listener = {
	.data_offer = device_data_offer,
	.enter = device_enter,
	.leave = device_leave,
	.motion = device_motion,
	.drop = device_drop,
	.selection = device_selection,
};

static void registry_global(void *data, struct wl_registry *registry,
		uint32_t name, const char *interface, uint32_t version) {
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(wm_base, &window_wm_base_listener, NULL);
	} else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0) {
		decorations = wl_registry_bind(registry, name,
			&zxdg_decoration_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_seat_interface.name) == 0) {
		seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
	} else if (strcmp(interface, wl_data_device_manager_interface.name) == 0) {
		manager = wl_registry_bind(registry, name,
			&wl_data_device_manager_interface, version < 3 ? version : 3);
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

static void window_mapped(struct window *w) {
	say("MAPPED\n");
}

int main(void) {
	display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "drop-target-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || wm_base == NULL || seat == NULL
			|| manager == NULL) {
		fprintf(stderr, "drop-target-client: the compositor lacks a global it needs\n");
		return 2;
	}
	device = wl_data_device_manager_get_data_device(manager, seat);
	wl_data_device_add_listener(device, &device_listener, NULL);
	window.on_map = window_mapped;
	window_open(&window, compositor, wm_base, shm, decorations, "drop-target", 240,
		160, 0xff3366cc);
	wl_display_flush(display);

	signal(SIGTERM, handle_sigterm);
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!quit_now) {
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
