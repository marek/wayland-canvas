// A client of xdg-toplevel-icon-v1 for the scenarios: one solid xdg toplevel
// that gives itself an icon, then changes it on a signal. Arguments:
//   --title=<text>                     the window's title (default "icon-window")
//   --app-id=<text>                    its app id (none by default)
//   --icon-name=<name>                 the icon's theme name
//   --icon-buffer=<side>:<scale>:<hex> one square ARGB8888 buffer of the icon, filled with
//                                      the colour; repeatable
//   --icon-xrgb=<side>:<scale>:<hex>   the same in XRGB8888, its unused byte left zero
//   --then=<side>:<scale>:<hex>        the one buffer SIGUSR1 replaces the icon with
//   --colour=<hex>                     the window's own colour (default 0x3366cc)
// The icon is set before the window's first commit. SIGUSR1 sets the --then icon,
// SIGUSR2 sets no icon, both committing the surface, which is when an icon applies.
// SIGHUP unmaps the window with a null buffer and keeps the toplevel.
// Prints "SIZES <n> ..." when the compositor has told the sizes it draws,
// "MAPPED" when the window has a buffer, "ICON SET" or "ICON UNSET" for each
// change it has asked for and "UNMAPPED" after the null buffer. SIGTERM ends it.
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
#include "xdg-toplevel-icon-v1-client-protocol.h"
#include "xdg-window.h"

#define MAX_BUFFERS 8

struct icon_buffer {
	int side, scale, xrgb;
	uint32_t colour;
};

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decorations;
static struct xdg_toplevel_icon_manager_v1 *icon_manager;
static struct window window;
static const char *icon_name;
static struct icon_buffer buffers[MAX_BUFFERS];
static int buffer_count;
static struct icon_buffer then;
static int has_then;
static char sizes[128];
static volatile sig_atomic_t quit_now, replace_now, unset_now, unmap_now;

// `side:scale:hex` into `out`; an XRGB buffer keeps its unused byte zero.
static int parse_buffer(const char *text, struct icon_buffer *out, int xrgb) {
	unsigned side, scale;
	unsigned long colour;
	if (sscanf(text, "%u:%u:%lx", &side, &scale, &colour) != 3 || side == 0 || scale == 0) {
		return -1;
	}
	out->side = (int)side;
	out->scale = (int)scale;
	out->xrgb = xrgb;
	out->colour = xrgb ? (uint32_t)colour & 0x00ffffff : (uint32_t)colour | 0xff000000;
	return 0;
}

// Gives the toplevel an icon of `name` and the `count` buffers, or none when both are
// empty, and commits the surface so it applies. The way an app does it: the icon object
// and the buffers are destroyed once handed over.
static void set_icon(const char *name, const struct icon_buffer *list, int count) {
	struct xdg_toplevel_icon_v1 *icon = NULL;
	struct wl_buffer *made[MAX_BUFFERS];
	if (name != NULL || count > 0) {
		icon = xdg_toplevel_icon_manager_v1_create_icon(icon_manager);
		if (name != NULL) {
			xdg_toplevel_icon_v1_set_name(icon, name);
		}
		for (int i = 0; i < count; i++) {
			made[i] = pixel_buffer(shm, list[i].side, list[i].side, list[i].colour,
				list[i].xrgb ? WL_SHM_FORMAT_XRGB8888 : WL_SHM_FORMAT_ARGB8888);
			xdg_toplevel_icon_v1_add_buffer(icon, made[i], list[i].scale);
		}
	}
	xdg_toplevel_icon_manager_v1_set_icon(icon_manager, window.toplevel, icon);
	if (icon != NULL) {
		xdg_toplevel_icon_v1_destroy(icon);
		for (int i = 0; i < count; i++) {
			wl_buffer_destroy(made[i]);
		}
	}
	say(icon != NULL ? "ICON SET\n" : "ICON UNSET\n");
}

static void before_first_commit(struct window *w) {
	if (icon_name != NULL || buffer_count > 0) {
		set_icon(icon_name, buffers, buffer_count);
	}
}

static void window_mapped(struct window *w) {
	say("MAPPED\n");
}

static void icon_size(void *data, struct xdg_toplevel_icon_manager_v1 *manager, int32_t size) {
	size_t used = strlen(sizes);
	snprintf(sizes + used, sizeof sizes - used, " %d", size);
}

static void icon_sizes_done(void *data, struct xdg_toplevel_icon_manager_v1 *manager) {
	say("SIZES%s\n", sizes);
}

static const struct xdg_toplevel_icon_manager_v1_listener icon_manager_listener = {
	.icon_size = icon_size,
	.done = icon_sizes_done,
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
	} else if (strcmp(interface, xdg_toplevel_icon_manager_v1_interface.name) == 0) {
		icon_manager = wl_registry_bind(registry, name,
			&xdg_toplevel_icon_manager_v1_interface, 1);
		xdg_toplevel_icon_manager_v1_add_listener(icon_manager, &icon_manager_listener, NULL);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
		uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static void handle_signal(int number) {
	if (number == SIGUSR1) {
		replace_now = 1;
	} else if (number == SIGUSR2) {
		unset_now = 1;
	} else if (number == SIGHUP) {
		unmap_now = 1;
	} else {
		quit_now = 1;
	}
}

int main(int argc, char **argv) {
	const char *title = "icon-window";
	uint32_t colour = 0xff3366cc;
	for (int i = 1; i < argc; i++) {
		if (strncmp(argv[i], "--title=", 8) == 0) {
			title = argv[i] + 8;
		} else if (strncmp(argv[i], "--app-id=", 9) == 0) {
			window.app_id = argv[i] + 9;
		} else if (strncmp(argv[i], "--icon-name=", 12) == 0) {
			icon_name = argv[i] + 12;
		} else if (strncmp(argv[i], "--icon-buffer=", 14) == 0
				|| strncmp(argv[i], "--icon-xrgb=", 12) == 0) {
			int xrgb = argv[i][7] == 'x';
			const char *spec = argv[i] + (xrgb ? 12 : 14);
			if (buffer_count == MAX_BUFFERS || parse_buffer(spec, &buffers[buffer_count], xrgb) < 0) {
				fprintf(stderr, "icon-client: bad %s\n", argv[i]);
				return 2;
			}
			buffer_count++;
		} else if (strncmp(argv[i], "--then=", 7) == 0) {
			if (parse_buffer(argv[i] + 7, &then, 0) < 0) {
				fprintf(stderr, "icon-client: bad %s\n", argv[i]);
				return 2;
			}
			has_then = 1;
		} else if (strncmp(argv[i], "--colour=", 9) == 0) {
			colour = (uint32_t)strtoul(argv[i] + 9, NULL, 16) | 0xff000000;
		}
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "icon-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || wm_base == NULL) {
		fprintf(stderr, "icon-client: the compositor offers no shell\n");
		return 2;
	}
	if (icon_manager == NULL) {
		say("NO ICON MANAGER\n");
		return 2;
	}
	window.on_map = window_mapped;
	window.before_commit = before_first_commit;
	window_open(&window, compositor, wm_base, shm, decorations, title, 160, 100, colour);
	wl_display_flush(display);

	signal(SIGTERM, handle_signal);
	signal(SIGUSR1, handle_signal);
	signal(SIGUSR2, handle_signal);
	signal(SIGHUP, handle_signal);
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!quit_now) {
		if (replace_now && has_then && window.toplevel != NULL) {
			replace_now = 0;
			set_icon(NULL, &then, 1);
			wl_surface_commit(window.surface);
		}
		if (unset_now && window.toplevel != NULL) {
			unset_now = 0;
			set_icon(NULL, NULL, 0);
			wl_surface_commit(window.surface);
		}
		if (unmap_now && window.toplevel != NULL) {
			unmap_now = 0;
			wl_surface_attach(window.surface, NULL, 0, 0);
			wl_surface_commit(window.surface);
			say("UNMAPPED\n");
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
