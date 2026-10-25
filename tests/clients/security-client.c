// A sandbox engine for the scenarios (what flatpak does with
// security-context-v1): it lists the globals the compositor offers it as a
// plain client (PLAIN <interface>, then PLAIN DONE), opens a listening socket
// in the directory argv[1] and has the compositor attach a security context to
// it, then connects through the socket and lists what that connection is
// offered (SANDBOXED <interface>, then SANDBOXED DONE). Last it asks that
// connection to bind a privileged global by the name the plain connection
// learned, and reports whether the compositor refused (BIND REFUSED, else BIND ALLOWED).
// Then it closes the context's close fd and waits for the socket to stop
// accepting (CONTEXT ENDED). NO SECURITY CONTEXT when the compositor offers no
// manager.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>
#include "client-common.h"
#include "security-context-v1-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"

enum {
	max_globals = 128,
};

struct listing {
	const char *label;
	uint32_t names[max_globals];
	char interfaces[max_globals][64];
	int count;
	struct wp_security_context_manager_v1 *manager;
	struct wl_registry *registry;
};

static void registry_global(void *data, struct wl_registry *registry,
		uint32_t name, const char *interface, uint32_t version) {
	struct listing *list = data;
	if (list->count < max_globals) {
		list->names[list->count] = name;
		snprintf(list->interfaces[list->count], sizeof list->interfaces[0], "%s", interface);
		list->count++;
	}
	if (strcmp(interface, wp_security_context_manager_v1_interface.name) == 0) {
		list->manager = wl_registry_bind(registry, name,
			&wp_security_context_manager_v1_interface, 1);
	}
}

static void registry_global_remove(void *data, struct wl_registry *registry,
		uint32_t name) {}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static int list_globals(struct wl_display *display, struct listing *list) {
	list->registry = wl_display_get_registry(display);
	wl_registry_add_listener(list->registry, &registry_listener, list);
	if (wl_display_roundtrip(display) < 0) {
		return -1;
	}
	for (int i = 0; i < list->count; i++) {
		say("%s %s\n", list->label, list->interfaces[i]);
	}
	say("%s DONE\n", list->label);
	return 0;
}

static uint32_t name_of(const struct listing *list, const char *interface) {
	for (int i = 0; i < list->count; i++) {
		if (strcmp(list->interfaces[i], interface) == 0) {
			return list->names[i];
		}
	}
	return 0;
}

int main(int argc, char **argv) {
	if (argc < 2 || chdir(argv[1]) != 0) {
		fprintf(stderr, "security-client: needs a directory to put its socket in\n");
		return 2;
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "security-client: no Wayland display\n");
		return 2;
	}
	struct listing plain = {.label = "PLAIN"};
	if (list_globals(display, &plain) < 0) {
		return 2;
	}
	if (plain.manager == NULL) {
		say("NO SECURITY CONTEXT\n");
		return 0;
	}

	const char *socket_name = "ctx.sock";
	unlink(socket_name);
	int listen_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	snprintf(address.sun_path, sizeof address.sun_path, "%s", socket_name);
	if (listen_fd < 0 || bind(listen_fd, (struct sockaddr *)&address, sizeof address) != 0
			|| listen(listen_fd, 4) != 0) {
		say("NO SOCKET\n");
		return 2;
	}
	int close_pipe[2];
	if (pipe2(close_pipe, O_CLOEXEC) != 0) {
		return 2;
	}
	struct wp_security_context_v1 *context =
		wp_security_context_manager_v1_create_listener(plain.manager, listen_fd, close_pipe[0]);
	wp_security_context_v1_set_sandbox_engine(context, "canvas.test");
	wp_security_context_v1_set_app_id(context, "canvas.test.app");
	wp_security_context_v1_commit(context);
	wp_security_context_v1_destroy(context);
	wl_display_roundtrip(display);
	close(listen_fd); // the compositor holds its own
	say("CONTEXT COMMITTED\n");

	int client_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (client_fd < 0 || connect(client_fd, (struct sockaddr *)&address, sizeof address) != 0) {
		say("NO CONNECTION\n");
		return 2;
	}
	struct wl_display *sandboxed_display = wl_display_connect_to_fd(client_fd);
	if (sandboxed_display == NULL) {
		say("NO CONNECTION\n");
		return 2;
	}
	struct listing sandboxed = {.label = "SANDBOXED"};
	if (list_globals(sandboxed_display, &sandboxed) < 0) {
		say("SANDBOXED FAILED\n");
		return 2;
	}

	// Knowing the name of a global it was not offered does not help.
	uint32_t hidden = name_of(&plain, zwp_virtual_keyboard_manager_v1_interface.name);
	if (hidden != 0) {
		wl_registry_bind(sandboxed.registry, hidden, &zwp_virtual_keyboard_manager_v1_interface, 1);
		wl_display_roundtrip(sandboxed_display);
		say(wl_display_get_error(sandboxed_display) == EPROTO ? "BIND REFUSED\n" : "BIND ALLOWED\n");
	}

	// The close fd's hang-up ends the context: the socket stops accepting.
	close(close_pipe[1]);
	for (int tries = 0; tries < 60; tries++) {
		int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
		int refused = connect(probe, (struct sockaddr *)&address, sizeof address) != 0
			&& (errno == ECONNREFUSED || errno == ENOENT);
		close(probe);
		if (refused) {
			say("CONTEXT ENDED\n");
			break;
		}
		wl_display_roundtrip(display);
		usleep(50 * 1000);
	}
	unlink(socket_name);
	return 0;
}
