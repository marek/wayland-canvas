// A client that maps many windows at once, for the scenarios that need more
// windows on a desktop than foot is worth starting for. Opens --count=<n>
// small solid xdg toplevels (default 1) titled <prefix>-1 ... <prefix>-<n>
// (--prefix=<text>, default "win"), --size=<w>x<h> (160x100), each of
// --colour=<hex>, and with --app-id=<text> named by that app id (none by
// default). Prints "MAPPED <k>" as the k-th window maps. With --hold-map=<ms>
// every window sends its initial commit at once, so the compositor knows it,
// but gets no buffer, and so does not map, until <ms> after the client
// started (0, the default: no hold). SIGTERM ends it.
#define _GNU_SOURCE
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include "client-common.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-window.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decorations;
static int mapped_count;
static volatile sig_atomic_t quit_now;

static long monotonic_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000L + now.tv_nsec / 1000000L;
}

static void window_mapped(struct window *window) {
	say("MAPPED %d\n", ++mapped_count);
}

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

int main(int argc, char **argv) {
	const long started = monotonic_ms();
	int count = 1, width = 160, height = 100;
	long hold_ms = 0;
	const char *prefix = "win";
	const char *app_id = NULL;
	uint32_t colour = 0xff3366cc;
	for (int i = 1; i < argc; i++) {
		if (strncmp(argv[i], "--count=", 8) == 0) {
			count = atoi(argv[i] + 8);
		} else if (strncmp(argv[i], "--prefix=", 9) == 0) {
			prefix = argv[i] + 9;
		} else if (strncmp(argv[i], "--size=", 7) == 0) {
			sscanf(argv[i] + 7, "%dx%d", &width, &height);
		} else if (strncmp(argv[i], "--colour=", 9) == 0) {
			colour = (uint32_t)strtoul(argv[i] + 9, NULL, 16) | 0xff000000;
		} else if (strncmp(argv[i], "--app-id=", 9) == 0) {
			app_id = argv[i] + 9;
		} else if (strncmp(argv[i], "--hold-map=", 11) == 0) {
			hold_ms = atol(argv[i] + 11);
		}
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "windows-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || wm_base == NULL) {
		fprintf(stderr, "windows-client: the compositor offers no shell\n");
		return 2;
	}
	if (count < 1) {
		count = 1;
	}
	struct window *windows = calloc((size_t)count, sizeof *windows);
	for (int i = 0; i < count; i++) {
		char title[64];
		snprintf(title, sizeof title, "%s-%d", prefix, i + 1);
		windows[i].on_map = window_mapped;
		windows[i].app_id = app_id;
		windows[i].hold_first_buffer = hold_ms > 0;
		window_open(&windows[i], compositor, wm_base, shm, decorations, title, width,
			height, colour);
	}
	wl_display_flush(display);

	signal(SIGTERM, handle_sigterm);
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	bool held = hold_ms > 0;
	while (!quit_now) {
		if (held && monotonic_ms() - started >= hold_ms) {
			held = false;
			for (int i = 0; i < count; i++) {
				window_release(&windows[i]);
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
