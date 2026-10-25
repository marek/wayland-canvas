// The drag half of the drag-and-drop scenario: one window, titled
// "drag-source", that starts a drag with the serial of the pointer press that
// was sent to it, offering "text/plain" with the text "dropped-payload".
// --stale makes the request carry a serial the compositor never issued, which
// it must refuse. Prints each thing that happens to the drag: DRAG STARTED,
// TARGET <mime|none>, ACTION <n>, SENT <mime>, DROP PERFORMED, FINISHED and
// CANCELLED. SIGTERM ends it.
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

enum {
	left_button = 0x110,
	stale_serial_jump = 1000,
};

static const char payload[] = "dropped-payload";

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decorations;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct wl_data_device_manager *manager;
static struct wl_data_device *device;
static struct wl_data_source *source;
static struct window window;
static int stale;
static volatile sig_atomic_t quit_now;

static void source_target(void *data, struct wl_data_source *s, const char *mime) {
	say("TARGET %s\n", mime != NULL ? mime : "none");
}

static void source_send(void *data, struct wl_data_source *s, const char *mime,
		int32_t fd) {
	ssize_t written = write(fd, payload, sizeof payload - 1);
	(void)written;
	close(fd);
	say("SENT %s\n", mime);
}

static void source_gone(struct wl_data_source *s) {
	wl_data_source_destroy(s);
	if (source == s) {
		source = NULL;
	}
}

static void source_cancelled(void *data, struct wl_data_source *s) {
	say("CANCELLED\n");
	source_gone(s);
}

static void source_drop_performed(void *data, struct wl_data_source *s) {
	say("DROP PERFORMED\n");
}

static void source_finished(void *data, struct wl_data_source *s) {
	say("FINISHED\n");
	source_gone(s);
}

static void source_action(void *data, struct wl_data_source *s, uint32_t action) {
	say("ACTION %u\n", action);
}

static const struct wl_data_source_listener source_listener = {
	.target = source_target,
	.send = source_send,
	.cancelled = source_cancelled,
	.dnd_drop_performed = source_drop_performed,
	.dnd_finished = source_finished,
	.action = source_action,
};

static void pointer_enter(void *data, struct wl_pointer *p, uint32_t serial,
		struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {}

static void pointer_leave(void *data, struct wl_pointer *p, uint32_t serial,
		struct wl_surface *surface) {}

static void pointer_motion(void *data, struct wl_pointer *p, uint32_t time,
		wl_fixed_t x, wl_fixed_t y) {}

static void pointer_axis(void *data, struct wl_pointer *p, uint32_t time,
		uint32_t axis, wl_fixed_t value) {}

static void pointer_button(void *data, struct wl_pointer *p, uint32_t serial,
		uint32_t time, uint32_t button, uint32_t state) {
	if (button != left_button || state != WL_POINTER_BUTTON_STATE_PRESSED
			|| source != NULL || device == NULL) {
		return;
	}
	source = wl_data_device_manager_create_data_source(manager);
	wl_data_source_add_listener(source, &source_listener, NULL);
	wl_data_source_offer(source, "text/plain");
	wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
	wl_data_device_start_drag(device, source, window.surface, NULL,
		stale ? serial + stale_serial_jump : serial);
	say("DRAG STARTED\n");
}

static const struct wl_pointer_listener pointer_listener = {
	.enter = pointer_enter,
	.leave = pointer_leave,
	.motion = pointer_motion,
	.button = pointer_button,
	.axis = pointer_axis,
};

static void seat_capabilities(void *data, struct wl_seat *s, uint32_t capabilities) {
	if ((capabilities & WL_SEAT_CAPABILITY_POINTER) != 0 && pointer == NULL) {
		pointer = wl_seat_get_pointer(s);
		wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	}
}

static const struct wl_seat_listener seat_listener = {
	.capabilities = seat_capabilities,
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
		wl_seat_add_listener(seat, &seat_listener, NULL);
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

int main(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--stale") == 0) {
			stale = 1;
		}
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "drag-source-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || wm_base == NULL || seat == NULL
			|| manager == NULL) {
		fprintf(stderr, "drag-source-client: the compositor lacks a global it needs\n");
		return 2;
	}
	device = wl_data_device_manager_get_data_device(manager, seat);
	window.on_map = window_mapped;
	window_open(&window, compositor, wm_base, shm, decorations, "drag-source", 240,
		160, 0xffcc6633);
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
