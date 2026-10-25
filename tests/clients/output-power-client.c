// An output-power client for the scenarios, the way wlopm and swayidle's
// dpms commands work: takes zwlr_output_power_v1 of every output (or of the
// one named on the command line) and reports each mode the compositor
// announces as `MODE <output> on|off`, `FAILED <output>` when a control is
// refused. SIGUSR1 asks for every controlled output to be off, SIGUSR2 for
// on; the report answers each, and SIGTERM lets go and exits.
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
#include "wlr-output-power-management-unstable-v1-client-protocol.h"

static struct zwlr_output_power_manager_v1 *manager;
static struct wl_list outputs;
static volatile sig_atomic_t want_off, want_on, quit;
static const char *only;

struct output {
	struct wl_list link;
	struct wl_output *wl;
	struct zwlr_output_power_v1 *power;
	char *name;
};

static void output_name(void *data, struct wl_output *wl, const char *name) {
	struct output *output = data;
	free(output->name);
	output->name = strdup(name);
}

static void output_ignore_geometry(void *data, struct wl_output *wl, int32_t x,
	int32_t y, int32_t w, int32_t h, int32_t subpixel, const char *make,
	const char *model, int32_t transform) {}
static void output_ignore_mode(void *data, struct wl_output *wl, uint32_t flags,
	int32_t w, int32_t h, int32_t refresh) {}
static void output_ignore_done(void *data, struct wl_output *wl) {}
static void output_ignore_scale(void *data, struct wl_output *wl, int32_t factor) {}
static void output_ignore_description(void *data, struct wl_output *wl,
	const char *description) {}

static const struct wl_output_listener output_listener = {
	.geometry = output_ignore_geometry,
	.mode = output_ignore_mode,
	.done = output_ignore_done,
	.scale = output_ignore_scale,
	.name = output_name,
	.description = output_ignore_description,
};

static void power_mode(void *data, struct zwlr_output_power_v1 *power, uint32_t mode) {
	struct output *output = data;
	say("MODE %s %s\n", output->name, mode == ZWLR_OUTPUT_POWER_V1_MODE_ON ? "on" : "off");
}

static void power_failed(void *data, struct zwlr_output_power_v1 *power) {
	struct output *output = data;
	say("FAILED %s\n", output->name);
}

static const struct zwlr_output_power_v1_listener power_listener = {
	.mode = power_mode,
	.failed = power_failed,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
		const char *interface, uint32_t version) {
	if (strcmp(interface, zwlr_output_power_manager_v1_interface.name) == 0) {
		manager = wl_registry_bind(registry, name,
			&zwlr_output_power_manager_v1_interface, 1);
	} else if (strcmp(interface, wl_output_interface.name) == 0 && version >= 4) {
		struct output *output = calloc(1, sizeof *output);
		output->wl = wl_registry_bind(registry, name, &wl_output_interface, 4);
		wl_output_add_listener(output->wl, &output_listener, output);
		wl_list_insert(&outputs, &output->link);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
	uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static void handle_usr1(int signal) {
	want_off = 1;
}

static void handle_usr2(int signal) {
	want_on = 1;
}

static void handle_term(int signal) {
	quit = 1;
}

static void set_all(enum zwlr_output_power_v1_mode mode) {
	struct output *output;
	wl_list_for_each(output, &outputs, link) {
		if (output->power != NULL) {
			zwlr_output_power_v1_set_mode(output->power, mode);
		}
	}
}

int main(int argc, char **argv) {
	wl_list_init(&outputs);
	if (argc > 1) {
		only = argv[1];
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "output-power-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	wl_display_roundtrip(display); // the outputs' names
	if (manager == NULL) {
		fprintf(stderr, "output-power-client: the compositor offers no output power management\n");
		return 2;
	}
	struct output *output;
	wl_list_for_each(output, &outputs, link) {
		if (output->name == NULL || (only != NULL && strcmp(only, output->name) != 0)) {
			continue;
		}
		output->power = zwlr_output_power_manager_v1_get_output_power(manager, output->wl);
		zwlr_output_power_v1_add_listener(output->power, &power_listener, output);
	}
	signal(SIGUSR1, handle_usr1);
	signal(SIGUSR2, handle_usr2);
	signal(SIGTERM, handle_term);
	wl_display_flush(display);
	say("READY\n");

	struct pollfd pfd = {.fd = wl_display_get_fd(display), .events = POLLIN};
	while (!quit) {
		if (want_off) {
			want_off = 0;
			set_all(ZWLR_OUTPUT_POWER_V1_MODE_OFF);
		}
		if (want_on) {
			want_on = 0;
			set_all(ZWLR_OUTPUT_POWER_V1_MODE_ON);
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
	wl_list_for_each(output, &outputs, link) {
		if (output->power != NULL) {
			zwlr_output_power_v1_destroy(output->power);
		}
	}
	wl_display_flush(display);
	wl_display_roundtrip(display);
	return 0;
}
