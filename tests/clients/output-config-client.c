// An output-management client for the scenarios, the way wlr-randr, kanshi and
// wdisplays work: binds zwlr_output_manager_v1 and prints what it is told, one
// line per head on every `done`:
//   HEAD <name> enabled=<0|1> x=<x> y=<y> scale=<s> size=<w>x<h>
// Each SIGUSR1 runs the next line of the script file named on the command line:
//   apply|test <name>|* [enabled=0|1] [scale=<s>] [x=<n>] [y=<n>] [size=<w>x<h>]
// A head the line does not name is sent back as it was (a disabled one stays
// disabled). The answer is printed as `RESULT <op> <name> succeeded|failed|
// cancelled`. SIGTERM exits.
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
#include "wlr-output-management-unstable-v1-client-protocol.h"

static struct zwlr_output_manager_v1 *manager;
static struct wl_list heads;
static uint32_t serial;
static volatile sig_atomic_t run_next, quit;
static FILE *script;
static char current_result[256];

struct mode {
	struct wl_list link;
	struct zwlr_output_mode_v1 *wl;
	int32_t width, height;
};

struct head {
	struct wl_list link;
	struct zwlr_output_head_v1 *wl;
	struct wl_list modes;
	struct mode *current;
	char *name;
	int enabled;
	int32_t x, y;
	double scale;
};

static void mode_size(void *data, struct zwlr_output_mode_v1 *wl, int32_t w, int32_t h) {
	struct mode *mode = data;
	mode->width = w;
	mode->height = h;
}
static void mode_refresh(void *data, struct zwlr_output_mode_v1 *wl, int32_t refresh) {}
static void mode_preferred(void *data, struct zwlr_output_mode_v1 *wl) {}
static void mode_finished(void *data, struct zwlr_output_mode_v1 *wl) {}
static const struct zwlr_output_mode_v1_listener mode_listener = {
	.size = mode_size, .refresh = mode_refresh, .preferred = mode_preferred,
	.finished = mode_finished,
};

static void head_name(void *data, struct zwlr_output_head_v1 *wl, const char *name) {
	struct head *head = data;
	free(head->name);
	head->name = strdup(name);
}
static void head_description(void *data, struct zwlr_output_head_v1 *wl, const char *d) {}
static void head_physical_size(void *data, struct zwlr_output_head_v1 *wl, int32_t w, int32_t h) {}
static void head_mode(void *data, struct zwlr_output_head_v1 *wl, struct zwlr_output_mode_v1 *wl_mode) {
	struct head *head = data;
	struct mode *mode = calloc(1, sizeof *mode);
	mode->wl = wl_mode;
	zwlr_output_mode_v1_add_listener(wl_mode, &mode_listener, mode);
	wl_list_insert(&head->modes, &mode->link);
}
static void head_enabled(void *data, struct zwlr_output_head_v1 *wl, int32_t enabled) {
	((struct head *)data)->enabled = enabled;
}
static void head_current_mode(void *data, struct zwlr_output_head_v1 *wl, struct zwlr_output_mode_v1 *wl_mode) {
	struct head *head = data;
	struct mode *mode;
	wl_list_for_each(mode, &head->modes, link) {
		if (mode->wl == wl_mode) {
			head->current = mode;
		}
	}
}
static void head_position(void *data, struct zwlr_output_head_v1 *wl, int32_t x, int32_t y) {
	struct head *head = data;
	head->x = x;
	head->y = y;
}
static void head_transform(void *data, struct zwlr_output_head_v1 *wl, int32_t transform) {}
static void head_scale(void *data, struct zwlr_output_head_v1 *wl, wl_fixed_t scale) {
	((struct head *)data)->scale = wl_fixed_to_double(scale);
}
static void head_finished(void *data, struct zwlr_output_head_v1 *wl) {}
static const struct zwlr_output_head_v1_listener head_listener = {
	.name = head_name, .description = head_description, .physical_size = head_physical_size,
	.mode = head_mode, .enabled = head_enabled, .current_mode = head_current_mode,
	.position = head_position, .transform = head_transform, .scale = head_scale,
	.finished = head_finished,
};

static void manager_head(void *data, struct zwlr_output_manager_v1 *wl, struct zwlr_output_head_v1 *wl_head) {
	struct head *head = calloc(1, sizeof *head);
	head->wl = wl_head;
	wl_list_init(&head->modes);
	zwlr_output_head_v1_add_listener(wl_head, &head_listener, head);
	wl_list_insert(&heads, &head->link);
}
static void manager_done(void *data, struct zwlr_output_manager_v1 *wl, uint32_t done_serial) {
	serial = done_serial;
	struct head *head;
	wl_list_for_each_reverse(head, &heads, link) {
		int w = head->current != NULL ? head->current->width : 0;
		int h = head->current != NULL ? head->current->height : 0;
		say("HEAD %s enabled=%d x=%d y=%d scale=%.2f size=%dx%d\n", head->name,
			head->enabled, head->x, head->y, head->scale, w, h);
	}
}
static void manager_finished(void *data, struct zwlr_output_manager_v1 *wl) {}
static const struct zwlr_output_manager_v1_listener manager_listener = {
	.head = manager_head, .done = manager_done, .finished = manager_finished,
};

static void config_succeeded(void *data, struct zwlr_output_configuration_v1 *config) {
	say("RESULT %s succeeded\n", current_result);
	zwlr_output_configuration_v1_destroy(config);
}
static void config_failed(void *data, struct zwlr_output_configuration_v1 *config) {
	say("RESULT %s failed\n", current_result);
	zwlr_output_configuration_v1_destroy(config);
}
static void config_cancelled(void *data, struct zwlr_output_configuration_v1 *config) {
	say("RESULT %s cancelled\n", current_result);
	zwlr_output_configuration_v1_destroy(config);
}
static const struct zwlr_output_configuration_v1_listener config_listener = {
	.succeeded = config_succeeded, .failed = config_failed, .cancelled = config_cancelled,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
		const char *interface, uint32_t version) {
	if (strcmp(interface, zwlr_output_manager_v1_interface.name) == 0) {
		manager = wl_registry_bind(registry, name, &zwlr_output_manager_v1_interface, 1);
	}
}
static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {
	.global = registry_global, .global_remove = registry_global_remove,
};

// Runs one script line against the heads as last told.
static void run_line(struct wl_display *display, char *line) {
	char *op = strtok(line, " \t\n");
	char *target = strtok(NULL, " \t\n");
	if (op == NULL || target == NULL) {
		return;
	}
	int test = strcmp(op, "test") == 0;
	snprintf(current_result, sizeof current_result, "%s %s", op, target);
	struct zwlr_output_configuration_v1 *config =
		zwlr_output_manager_v1_create_configuration(manager, serial);
	zwlr_output_configuration_v1_add_listener(config, &config_listener, NULL);
	char *props[8];
	int count = 0;
	for (char *word = strtok(NULL, " \t\n"); word != NULL && count < 8; word = strtok(NULL, " \t\n")) {
		props[count++] = word;
	}
	struct head *head;
	wl_list_for_each_reverse(head, &heads, link) {
		int named = strcmp(target, "*") == 0 || strcmp(target, head->name) == 0;
		int enabled = head->enabled;
		for (int i = 0; named && i < count; i++) {
			if (strncmp(props[i], "enabled=", 8) == 0) {
				enabled = atoi(props[i] + 8);
			}
		}
		if (!enabled) {
			zwlr_output_configuration_v1_disable_head(config, head->wl);
			continue;
		}
		struct zwlr_output_configuration_head_v1 *ch =
			zwlr_output_configuration_v1_enable_head(config, head->wl);
		int nx = head->x, ny = head->y, moved = 0;
		for (int i = 0; named && i < count; i++) {
			int w, h;
			if (strncmp(props[i], "scale=", 6) == 0) {
				zwlr_output_configuration_head_v1_set_scale(ch, wl_fixed_from_double(atof(props[i] + 6)));
			} else if (strncmp(props[i], "x=", 2) == 0) {
				nx = atoi(props[i] + 2);
				moved = 1;
			} else if (strncmp(props[i], "y=", 2) == 0) {
				ny = atoi(props[i] + 2);
				moved = 1;
			} else if (sscanf(props[i], "size=%dx%d", &w, &h) == 2) {
				zwlr_output_configuration_head_v1_set_custom_mode(ch, w, h, 0);
			}
		}
		if (moved) {
			zwlr_output_configuration_head_v1_set_position(ch, nx, ny);
		}
	}
	if (test) {
		zwlr_output_configuration_v1_test(config);
	} else {
		zwlr_output_configuration_v1_apply(config);
	}
	wl_display_flush(display);
}

static void handle_usr1(int signal) { run_next = 1; }
static void handle_term(int signal) { quit = 1; }

int main(int argc, char **argv) {
	wl_list_init(&heads);
	if (argc < 2 || (script = fopen(argv[1], "r")) == NULL) {
		fprintf(stderr, "usage: output-config-client <script>\n");
		return 2;
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "output-config-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (manager == NULL) {
		fprintf(stderr, "output-config-client: the compositor offers no output management\n");
		return 2;
	}
	zwlr_output_manager_v1_add_listener(manager, &manager_listener, NULL);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display);
	signal(SIGUSR1, handle_usr1);
	signal(SIGTERM, handle_term);
	say("READY\n");
	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!quit) {
		if (run_next) {
			run_next = 0;
			char line[512];
			if (fgets(line, sizeof line, script) != NULL) {
				run_line(display, line);
			}
		}
		wl_display_flush(display);
		if (poll(&pfd, 1, 50) > 0 && (pfd.revents & POLLIN)) {
			if (wl_display_dispatch(display) == -1) {
				return 0;
			}
		} else {
			wl_display_dispatch_pending(display);
		}
	}
	return 0;
}
