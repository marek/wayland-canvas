// An input method for the scenarios, the part of fcitx5 the compositor's
// relay depends on. It reports what the compositor tells it, one line each:
// IM ACTIVATE, IM DEACTIVATE, IM SURROUNDING <text> <cursor> <anchor>,
// IM CONTENT <hint> <purpose>, IM DONE, IM UNAVAILABLE, IM POPUP <x> <y> <w>
// <h> (where the text cursor is in the popup's own px) and IM GRAB and IM
// RELEASE for its keyboard grab, which it holds while active, with IM KEY
// <evdev code> pressed|released for each key the grab receives. The A key
// starts a pre-edit string (IM PREEDIT), the B key deletes two characters
// around the cursor and commits "かな" (IM COMMIT); both are swallowed. Every
// other key goes back through a virtual keyboard of its own, as fcitx5 does
// with the keys it has no use for. The popup surface is one solid colour:
// --popup=WxH, --colour=0xRRGGBB.
#define _GNU_SOURCE
#include <linux/input-event-codes.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include "client-common.h"
#include "input-method-unstable-v2-client-protocol.h"
#include "virtual-keyboard-unstable-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct zwp_input_method_manager_v2 *method_manager;
static struct zwp_virtual_keyboard_manager_v1 *keyboard_manager;
static struct zwp_input_method_v2 *method;
static struct zwp_input_method_keyboard_grab_v2 *grab;
static struct zwp_virtual_keyboard_v1 *forward;
static int popup_w = 160, popup_h = 60;
static uint32_t fill = 0xffa0c020;
static int pending_active, active;
static uint32_t serial;
static volatile sig_atomic_t exit_now;

static void method_activate(void *data, struct zwp_input_method_v2 *m) {
	pending_active = 1;
	say("IM ACTIVATE\n");
}

static void method_deactivate(void *data, struct zwp_input_method_v2 *m) {
	pending_active = 0;
	say("IM DEACTIVATE\n");
}

static void method_surrounding_text(void *data, struct zwp_input_method_v2 *m,
		const char *text, uint32_t cursor, uint32_t anchor) {
	say("IM SURROUNDING %s %u %u\n", text, cursor, anchor);
}

static void method_text_change_cause(void *data, struct zwp_input_method_v2 *m,
		uint32_t cause) {}

static void method_content_type(void *data, struct zwp_input_method_v2 *m,
		uint32_t hint, uint32_t purpose) {
	say("IM CONTENT %u %u\n", hint, purpose);
}

static void grab_keymap(void *data, struct zwp_input_method_keyboard_grab_v2 *g,
		uint32_t format, int32_t fd, uint32_t size) {
	// The keys handed back must be read with the keymap they were typed on.
	zwp_virtual_keyboard_v1_keymap(forward, format, fd, size);
	close(fd);
}

static void send_commit(void) {
	zwp_input_method_v2_commit(method, serial);
}

static void grab_key(void *data, struct zwp_input_method_keyboard_grab_v2 *g,
		uint32_t key_serial, uint32_t time, uint32_t key, uint32_t state) {
	int pressed = state == WL_KEYBOARD_KEY_STATE_PRESSED;
	say("IM KEY %u %s\n", key, pressed ? "pressed" : "released");
	if (key == KEY_A || key == KEY_B) {
		if (pressed && key == KEY_A) {
			zwp_input_method_v2_set_preedit_string(method, "a-pre", 0, 5);
			send_commit();
			say("IM PREEDIT\n");
		} else if (pressed) {
			zwp_input_method_v2_delete_surrounding_text(method, 2, 0);
			zwp_input_method_v2_commit_string(method, "かな");
			send_commit();
			say("IM COMMIT\n");
		}
		return;
	}
	zwp_virtual_keyboard_v1_key(forward, time, key, state);
}

static void grab_modifiers(void *data, struct zwp_input_method_keyboard_grab_v2 *g,
		uint32_t mod_serial, uint32_t depressed, uint32_t latched, uint32_t locked,
		uint32_t group) {
	zwp_virtual_keyboard_v1_modifiers(forward, depressed, latched, locked, group);
}

static void grab_repeat_info(void *data, struct zwp_input_method_keyboard_grab_v2 *g,
		int32_t rate, int32_t delay) {}

static const struct zwp_input_method_keyboard_grab_v2_listener grab_listener = {
	.keymap = grab_keymap,
	.key = grab_key,
	.modifiers = grab_modifiers,
	.repeat_info = grab_repeat_info,
};

static void method_done(void *data, struct zwp_input_method_v2 *m) {
	serial++;
	int was_active = active;
	active = pending_active;
	say("IM DONE\n");
	if (active && grab == NULL) {
		grab = zwp_input_method_v2_grab_keyboard(method);
		zwp_input_method_keyboard_grab_v2_add_listener(grab, &grab_listener, NULL);
		say("IM GRAB\n");
	} else if (!active && was_active && grab != NULL) {
		zwp_input_method_keyboard_grab_v2_release(grab);
		grab = NULL;
		say("IM RELEASE\n");
	}
}

static void method_unavailable(void *data, struct zwp_input_method_v2 *m) {
	say("IM UNAVAILABLE\n");
	exit(0);
}

static const struct zwp_input_method_v2_listener method_listener = {
	.activate = method_activate,
	.deactivate = method_deactivate,
	.surrounding_text = method_surrounding_text,
	.text_change_cause = method_text_change_cause,
	.content_type = method_content_type,
	.done = method_done,
	.unavailable = method_unavailable,
};

static void popup_rectangle(void *data, struct zwp_input_popup_surface_v2 *popup,
		int32_t x, int32_t y, int32_t width, int32_t height) {
	say("IM POPUP %d %d %d %d\n", x, y, width, height);
}

static const struct zwp_input_popup_surface_v2_listener popup_listener = {
	.text_input_rectangle = popup_rectangle,
};

static void seat_capabilities(void *data, struct wl_seat *s, uint32_t caps) {}

static void seat_name(void *data, struct wl_seat *s, const char *name) {}

static const struct wl_seat_listener seat_listener = {
	.capabilities = seat_capabilities,
	.name = seat_name,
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
	} else if (strcmp(interface, zwp_input_method_manager_v2_interface.name) == 0) {
		method_manager = wl_registry_bind(registry, name,
			&zwp_input_method_manager_v2_interface, 1);
	} else if (strcmp(interface, zwp_virtual_keyboard_manager_v1_interface.name) == 0) {
		keyboard_manager = wl_registry_bind(registry, name,
			&zwp_virtual_keyboard_manager_v1_interface, 1);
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
		if (strncmp(argv[i], "--popup=", 8) == 0) {
			sscanf(argv[i] + 8, "%dx%d", &popup_w, &popup_h);
		} else if (strncmp(argv[i], "--colour=", 9) == 0) {
			fill = (uint32_t)strtoul(argv[i] + 9, NULL, 16) | 0xff000000;
		}
	}
	struct wl_display *display = wl_display_connect(NULL);
	if (display == NULL) {
		fprintf(stderr, "input-method-client: no Wayland display\n");
		return 2;
	}
	struct wl_registry *registry = wl_display_get_registry(display);
	wl_registry_add_listener(registry, &registry_listener, NULL);
	wl_display_roundtrip(display);
	if (compositor == NULL || shm == NULL || seat == NULL) {
		fprintf(stderr, "input-method-client: the compositor offers no seat\n");
		return 2;
	}
	if (method_manager == NULL || keyboard_manager == NULL) {
		say("NO INPUT METHOD\n");
		return 0;
	}
	forward = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(keyboard_manager, seat);
	method = zwp_input_method_manager_v2_get_input_method(method_manager, seat);
	zwp_input_method_v2_add_listener(method, &method_listener, NULL);
	struct wl_surface *surface = wl_compositor_create_surface(compositor);
	struct zwp_input_popup_surface_v2 *popup =
		zwp_input_method_v2_get_input_popup_surface(method, surface);
	zwp_input_popup_surface_v2_add_listener(popup, &popup_listener, NULL);
	draw_solid(shm, surface, popup_w, popup_h, fill);
	say("IM READY\n");
	wl_display_flush(display);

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
