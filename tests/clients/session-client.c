// A client of xdg-session-management-v1 for the scenarios: one solid xdg
// toplevel named in a session of the compositor's. Arguments:
//   --session-id <id>   the session to ask for; none asks for a new one
//   --name <name>       what the toplevel is called in the session (default "main")
//   --restore           restore_toplevel, as an app asking its window back, and
//                       session_restore as the reason; else add_toplevel and launch
//   --title <text>      the window's title (default "session-client")
//   --app-id <text>     its app id (default "session-client")
//   --size <w>x<h>      the size it opens at when the compositor leaves it the
//                       choice (default 240x160)
// Prints one line per event, flushed: "created <session id>", "restored" (the
// session's), "replaced", and "toplevel-restored" (the window's). SIGTERM ends it.
#define _GNU_SOURCE
#include <errno.h>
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
#include "xdg-session-management-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "xdg-window.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decorations;
static struct xdg_session_manager_v1 *session_manager;
static struct xdg_session_v1 *session;
static const char *toplevel_name = "main";
static int restore;
static volatile sig_atomic_t quit_now;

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
	} else if (strcmp(interface, xdg_session_manager_v1_interface.name) == 0) {
		session_manager = wl_registry_bind(registry, name,
			&xdg_session_manager_v1_interface, 1);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
		uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static void session_created(void *data, struct xdg_session_v1 *session,
		const char *session_id) {
	say("created %s\n", session_id);
}

static void session_restored(void *data, struct xdg_session_v1 *session) {
	say("restored\n");
}

static void session_replaced(void *data, struct xdg_session_v1 *session) {
	say("replaced\n");
}

static const struct xdg_session_v1_listener session_listener = {
	.created = session_created,
	.restored = session_restored,
	.replaced = session_replaced,
};

static void toplevel_restored(void *data,
		struct xdg_toplevel_session_v1 *toplevel_session) {
	say("toplevel-restored\n");
}

static const struct xdg_toplevel_session_v1_listener toplevel_session_listener = {
	.restored = toplevel_restored,
};

// Named before the first commit: a window asks for its state back before it
// maps.
static void name_toplevel(struct window *window) {
	struct xdg_toplevel_session_v1 *toplevel_session = restore
		? xdg_session_v1_restore_toplevel(session, window->toplevel, toplevel_name)
		: xdg_session_v1_add_toplevel(session, window->toplevel, toplevel_name);
	xdg_toplevel_session_v1_add_listener(toplevel_session, &toplevel_session_listener, NULL);
}

static void handle_sigterm(int signal) {
	quit_now = 1;
}

int main(int argc, char **argv) {
	const char *session_id = NULL;
	const char *title = "session-client", *app_id = "session-client";
	int width = 240, height = 160;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--session-id") == 0 && i + 1 < argc) {
			session_id = argv[++i];
		} else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
			toplevel_name = argv[++i];
		} else if (strcmp(argv[i], "--restore") == 0) {
			restore = 1;
		} else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) {
			title = argv[++i];
		} else if (strcmp(argv[i], "--app-id") == 0 && i + 1 < argc) {
			app_id = argv[++i];
		} else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
			sscanf(argv[++i], "%dx%d", &width, &height);
		} else {
			fprintf(stderr, "session-client: unknown argument %s\n", argv[i]);
			return 2;
		}
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "session-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || wm_base == NULL) {
		fprintf(stderr, "session-client: the compositor offers no shell\n");
		return 2;
	}
	if (session_manager == NULL) {
		fprintf(stderr, "session-client: the compositor offers no session manager\n");
		return 2;
	}

	session = xdg_session_manager_v1_get_session(session_manager,
		restore ? XDG_SESSION_MANAGER_V1_REASON_SESSION_RESTORE
			: XDG_SESSION_MANAGER_V1_REASON_LAUNCH,
		session_id);
	xdg_session_v1_add_listener(session, &session_listener, NULL);

	struct window window = {.app_id = app_id, .before_commit = name_toplevel};
	window_open(&window, compositor, wm_base, shm, decorations, title, width, height,
		0xff3366cc);
	wl_display_flush(display);

	signal(SIGTERM, handle_sigterm);
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!quit_now) {
		wl_display_flush(display);
		if (poll(&pfd, 1, 100) > 0 && (pfd.revents & POLLIN)) {
			if (wl_display_dispatch(display) == -1) {
				if (wl_display_get_error(display) == EPROTO) {
					fprintf(stderr, "session-client: protocol error\n");
					return 1;
				}
				return 0;
			}
		} else {
			wl_display_dispatch_pending(display);
		}
	}
	return 0;
}
