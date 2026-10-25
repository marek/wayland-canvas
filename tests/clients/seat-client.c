// A keyboard client for the scenarios: maps one window of one solid colour and
// prints every keyboard event that reaches it, one line each (KEY <evdev code>
// pressed|released, KEYBOARD ENTER, KEYBOARD LEAVE). --inhibit asks for
// keyboard-shortcuts-inhibit on the window, and INHIBIT ACTIVE and INHIBIT
// INACTIVE report what the compositor answers. --size=WxH, --colour=0xRRGGBB,
// --title=<text>. The window asks for the server-side title bar.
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
#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decoration_manager;
static struct zwp_keyboard_shortcuts_inhibit_manager_v1 *inhibit_manager;
static struct wl_surface *surface;
static struct wl_keyboard *keyboard;
static struct wl_buffer *buffer;
static int width = 400, height = 300;
static uint32_t fill = 0xff2060a0;
static const char *title = "seat-client";
static int want_inhibit;
static int mapped;
static volatile sig_atomic_t exit_now;

static void surface_configure(void *data, struct xdg_surface *xdg,
		uint32_t serial) {
	xdg_surface_ack_configure(xdg, serial);
	if (buffer == NULL) {
		buffer = solid_buffer(shm, width, height, fill);
		if (buffer == NULL) {
			return;
		}
	}
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage_buffer(surface, 0, 0, width, height);
	wl_surface_commit(surface);
	if (!mapped) {
		mapped = 1;
		say("MAPPED %dx%d\n", width, height);
	}
}

static const struct xdg_surface_listener xdg_surface_listener = {
	.configure = surface_configure,
};

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
	exit(0);
}

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
		int32_t w, int32_t h, struct wl_array *states) {}

static const struct xdg_toplevel_listener toplevel_listener = {
	.configure = toplevel_configure,
	.close = toplevel_close,
};

static void wm_base_ping(void *data, struct xdg_wm_base *wb, uint32_t serial) {
	xdg_wm_base_pong(wb, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
	.ping = wm_base_ping,
};

static void keyboard_keymap(void *data, struct wl_keyboard *k, uint32_t format,
		int32_t fd, uint32_t size) {
	close(fd);
}

static void keyboard_enter(void *data, struct wl_keyboard *k, uint32_t serial,
		struct wl_surface *s, struct wl_array *keys) {
	say("KEYBOARD ENTER\n");
}

static void keyboard_leave(void *data, struct wl_keyboard *k, uint32_t serial,
		struct wl_surface *s) {
	say("KEYBOARD LEAVE\n");
}

static void keyboard_key(void *data, struct wl_keyboard *k, uint32_t serial,
		uint32_t time, uint32_t key, uint32_t state) {
	say("KEY %u %s\n", key,
		state == WL_KEYBOARD_KEY_STATE_PRESSED ? "pressed" : "released");
}

static void keyboard_modifiers(void *data, struct wl_keyboard *k,
		uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked,
		uint32_t group) {}

static void keyboard_repeat_info(void *data, struct wl_keyboard *k,
		int32_t rate, int32_t delay) {}

static const struct wl_keyboard_listener keyboard_listener = {
	.keymap = keyboard_keymap,
	.enter = keyboard_enter,
	.leave = keyboard_leave,
	.key = keyboard_key,
	.modifiers = keyboard_modifiers,
	.repeat_info = keyboard_repeat_info,
};

static void seat_capabilities(void *data, struct wl_seat *s, uint32_t caps) {
	if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && keyboard == NULL) {
		keyboard = wl_seat_get_keyboard(s);
		wl_keyboard_add_listener(keyboard, &keyboard_listener, NULL);
	}
}

static void seat_name(void *data, struct wl_seat *s, const char *name) {}

static const struct wl_seat_listener seat_listener = {
	.capabilities = seat_capabilities,
	.name = seat_name,
};

static void inhibitor_active(void *data,
		struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
	say("INHIBIT ACTIVE\n");
}

static void inhibitor_inactive(void *data,
		struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor) {
	say("INHIBIT INACTIVE\n");
}

static const struct zwp_keyboard_shortcuts_inhibitor_v1_listener inhibitor_listener = {
	.active = inhibitor_active,
	.inactive = inhibitor_inactive,
};

static void registry_global(void *data, struct wl_registry *registry,
		uint32_t name, const char *interface, uint32_t version) {
	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, wl_seat_interface.name) == 0) {
		seat = wl_registry_bind(registry, name, &wl_seat_interface, 5);
		wl_seat_add_listener(seat, &seat_listener, NULL);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0) {
		decoration_manager = wl_registry_bind(registry, name,
			&zxdg_decoration_manager_v1_interface, 1);
	} else if (strcmp(interface,
			zwp_keyboard_shortcuts_inhibit_manager_v1_interface.name) == 0) {
		inhibit_manager = wl_registry_bind(registry, name,
			&zwp_keyboard_shortcuts_inhibit_manager_v1_interface, 1);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
		uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static void handle_sigterm(int signal) {
	exit_now = 1;
}

int main(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		if (strncmp(argv[i], "--size=", 7) == 0) {
			sscanf(argv[i] + 7, "%dx%d", &width, &height);
		} else if (strncmp(argv[i], "--colour=", 9) == 0) {
			fill = (uint32_t)strtoul(argv[i] + 9, NULL, 16) | 0xff000000;
		} else if (strncmp(argv[i], "--title=", 8) == 0) {
			title = argv[i] + 8;
		} else if (strcmp(argv[i], "--inhibit") == 0) {
			want_inhibit = 1;
		}
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "seat-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display); // the seat's capabilities
	if (compositor == NULL || shm == NULL || wm_base == NULL || seat == NULL) {
		fprintf(stderr, "seat-client: the compositor offers no seat or shell\n");
		return 2;
	}
	if (want_inhibit && inhibit_manager == NULL) {
		say("NO INHIBIT MANAGER\n");
	}

	surface = wl_compositor_create_surface(compositor);
	struct xdg_surface *xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, surface);
	xdg_surface_add_listener(xdg_surface, &xdg_surface_listener, NULL);
	struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg_surface);
	xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
	xdg_toplevel_set_title(toplevel, title);
	if (decoration_manager != NULL) {
		struct zxdg_toplevel_decoration_v1 *decoration =
			zxdg_decoration_manager_v1_get_toplevel_decoration(decoration_manager,
				toplevel);
		zxdg_toplevel_decoration_v1_set_mode(decoration,
			ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
	if (want_inhibit && inhibit_manager != NULL) {
		struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor =
			zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(
				inhibit_manager, surface, seat);
		zwp_keyboard_shortcuts_inhibitor_v1_add_listener(inhibitor,
			&inhibitor_listener, NULL);
	}
	wl_surface_commit(surface);
	wl_display_flush(display);

	// A poll of its own, so SIGTERM interrupting the wait is seen at
	// once instead of ending the loop as a dispatch error.
	signal(SIGTERM, handle_sigterm);
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!exit_now) {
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
