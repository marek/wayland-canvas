// A seat client for the scenarios: maps one window of one solid colour and
// prints every keyboard and pointer event that reaches it, one line each:
// KEY <evdev code> pressed|released, KEYBOARD ENTER, KEYBOARD LEAVE,
// POINTER ENTER <x> <y>, POINTER MOTION <x> <y> (in the window's own px),
// POINTER LEAVE and RELATIVE <dx> <dy>. --inhibit asks for
// keyboard-shortcuts-inhibit on the window, and INHIBIT ACTIVE and INHIBIT
// INACTIVE report what the compositor answers. --lock and --confine=X,Y,W,H
// (a region of the window) ask for the pointer locked or confined, and LOCKED,
// UNLOCKED, CONFINED and UNCONFINED report what the compositor answers. The
// U key lets the constraint go (CONSTRAINT RELEASED), after --hint=X,Y told
// where the cursor should be put. --text-input=X,Y,W,H gives the window a
// text input (text-input-v3) that enables itself when it enters, with the
// text cursor at that rectangle of the window, and reports TEXT ENTER, TEXT
// LEAVE, TEXT PREEDIT <text> <begin> <end>, TEXT COMMIT <text>, TEXT DELETE
// <before> <after> and TEXT DONE. --layer=<namespace> makes the surface a
// layer-shell surface on the top layer, centred, holding the keyboard, instead
// of a window. --size=WxH, --colour=0xRRGGBB, --title=<text>. The window asks
// for the server-side title bar.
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
#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"
#include "keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *wm_base;
static struct zxdg_decoration_manager_v1 *decoration_manager;
static struct zwp_keyboard_shortcuts_inhibit_manager_v1 *inhibit_manager;
static struct zwp_pointer_constraints_v1 *pointer_constraints;
static struct zwp_relative_pointer_manager_v1 *relative_manager;
static struct zwlr_layer_shell_v1 *layer_shell;
static const char *layer_namespace;
static struct zwp_text_input_manager_v3 *text_input_manager;
static struct zwp_text_input_v3 *text_input;
static int want_text, text_x, text_y, text_w, text_h;
static struct wl_surface *surface;
static struct wl_keyboard *keyboard;
static struct wl_pointer *pointer;
static struct zwp_locked_pointer_v1 *locked_pointer;
static struct zwp_confined_pointer_v1 *confined_pointer;
static int want_lock, want_confine, want_hint;
static int region_x, region_y, region_w, region_h;
static double hint_x, hint_y;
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

static void layer_configure(void *data, struct zwlr_layer_surface_v1 *layer,
		uint32_t serial, uint32_t w, uint32_t h) {
	zwlr_layer_surface_v1_ack_configure(layer, serial);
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

static void layer_closed(void *data, struct zwlr_layer_surface_v1 *layer) {
	exit(0);
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
	.configure = layer_configure,
	.closed = layer_closed,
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
	if (key != KEY_U || state != WL_KEYBOARD_KEY_STATE_PRESSED) {
		return;
	}
	if (locked_pointer != NULL) {
		if (want_hint) {
			zwp_locked_pointer_v1_set_cursor_position_hint(locked_pointer,
				wl_fixed_from_double(hint_x), wl_fixed_from_double(hint_y));
			wl_surface_commit(surface);
		}
		zwp_locked_pointer_v1_destroy(locked_pointer);
		locked_pointer = NULL;
		say("CONSTRAINT RELEASED\n");
	} else if (confined_pointer != NULL) {
		zwp_confined_pointer_v1_destroy(confined_pointer);
		confined_pointer = NULL;
		say("CONSTRAINT RELEASED\n");
	}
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

static void pointer_enter(void *data, struct wl_pointer *p, uint32_t serial,
		struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
	say("POINTER ENTER %.3f %.3f\n", wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void pointer_leave(void *data, struct wl_pointer *p, uint32_t serial,
		struct wl_surface *s) {
	say("POINTER LEAVE\n");
}

static void pointer_motion(void *data, struct wl_pointer *p, uint32_t time,
		wl_fixed_t x, wl_fixed_t y) {
	say("POINTER MOTION %.3f %.3f\n", wl_fixed_to_double(x), wl_fixed_to_double(y));
}

static void pointer_button(void *data, struct wl_pointer *p, uint32_t serial,
		uint32_t time, uint32_t button, uint32_t state) {}

static void pointer_axis(void *data, struct wl_pointer *p, uint32_t time,
		uint32_t axis, wl_fixed_t value) {}

static void pointer_frame(void *data, struct wl_pointer *p) {}

static void pointer_axis_source(void *data, struct wl_pointer *p, uint32_t source) {}

static void pointer_axis_stop(void *data, struct wl_pointer *p, uint32_t time,
		uint32_t axis) {}

static void pointer_axis_discrete(void *data, struct wl_pointer *p, uint32_t axis,
		int32_t discrete) {}

static const struct wl_pointer_listener pointer_listener = {
	.enter = pointer_enter,
	.leave = pointer_leave,
	.motion = pointer_motion,
	.button = pointer_button,
	.axis = pointer_axis,
	.frame = pointer_frame,
	.axis_source = pointer_axis_source,
	.axis_stop = pointer_axis_stop,
	.axis_discrete = pointer_axis_discrete,
};

static void relative_motion(void *data, struct zwp_relative_pointer_v1 *relative,
		uint32_t time_hi, uint32_t time_lo, wl_fixed_t dx, wl_fixed_t dy,
		wl_fixed_t dx_unaccel, wl_fixed_t dy_unaccel) {
	say("RELATIVE %.1f %.1f\n", wl_fixed_to_double(dx), wl_fixed_to_double(dy));
}

static const struct zwp_relative_pointer_v1_listener relative_listener = {
	.relative_motion = relative_motion,
};

static void pointer_locked(void *data, struct zwp_locked_pointer_v1 *lock) {
	say("LOCKED\n");
}

static void pointer_unlocked(void *data, struct zwp_locked_pointer_v1 *lock) {
	say("UNLOCKED\n");
}

static const struct zwp_locked_pointer_v1_listener locked_listener = {
	.locked = pointer_locked,
	.unlocked = pointer_unlocked,
};

static void pointer_confined(void *data, struct zwp_confined_pointer_v1 *confine) {
	say("CONFINED\n");
}

static void pointer_unconfined(void *data, struct zwp_confined_pointer_v1 *confine) {
	say("UNCONFINED\n");
}

static const struct zwp_confined_pointer_v1_listener confined_listener = {
	.confined = pointer_confined,
	.unconfined = pointer_unconfined,
};

static void seat_capabilities(void *data, struct wl_seat *s, uint32_t caps) {
	if ((caps & WL_SEAT_CAPABILITY_POINTER) && pointer == NULL) {
		pointer = wl_seat_get_pointer(s);
		wl_pointer_add_listener(pointer, &pointer_listener, NULL);
	}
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

// The text input enables itself on entering the window and says where its
// text cursor is; it applies nothing of what the input method sends.
static void text_enter(void *data, struct zwp_text_input_v3 *input,
		struct wl_surface *s) {
	say("TEXT ENTER\n");
	zwp_text_input_v3_enable(input);
	zwp_text_input_v3_set_surrounding_text(input, "hello", 5, 5);
	zwp_text_input_v3_set_content_type(input, ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
		ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
	zwp_text_input_v3_set_cursor_rectangle(input, text_x, text_y, text_w, text_h);
	zwp_text_input_v3_commit(input);
}

static void text_leave(void *data, struct zwp_text_input_v3 *input,
		struct wl_surface *s) {
	say("TEXT LEAVE\n");
	zwp_text_input_v3_disable(input);
	zwp_text_input_v3_commit(input);
}

static void text_preedit_string(void *data, struct zwp_text_input_v3 *input,
		const char *text, int32_t begin, int32_t end) {
	say("TEXT PREEDIT %s %d %d\n", text != NULL ? text : "", begin, end);
}

static void text_commit_string(void *data, struct zwp_text_input_v3 *input,
		const char *text) {
	say("TEXT COMMIT %s\n", text != NULL ? text : "");
}

static void text_delete_surrounding_text(void *data, struct zwp_text_input_v3 *input,
		uint32_t before, uint32_t after) {
	say("TEXT DELETE %u %u\n", before, after);
}

static void text_done(void *data, struct zwp_text_input_v3 *input, uint32_t serial) {
	say("TEXT DONE\n");
}

static const struct zwp_text_input_v3_listener text_input_listener = {
	.enter = text_enter,
	.leave = text_leave,
	.preedit_string = text_preedit_string,
	.commit_string = text_commit_string,
	.delete_surrounding_text = text_delete_surrounding_text,
	.done = text_done,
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
	} else if (strcmp(interface, zwp_pointer_constraints_v1_interface.name) == 0) {
		pointer_constraints = wl_registry_bind(registry, name,
			&zwp_pointer_constraints_v1_interface, 1);
	} else if (strcmp(interface, zwp_relative_pointer_manager_v1_interface.name) == 0) {
		relative_manager = wl_registry_bind(registry, name,
			&zwp_relative_pointer_manager_v1_interface, 1);
	} else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
		layer_shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, 1);
	} else if (strcmp(interface, zwp_text_input_manager_v3_interface.name) == 0) {
		text_input_manager = wl_registry_bind(registry, name,
			&zwp_text_input_manager_v3_interface, 1);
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
		} else if (strcmp(argv[i], "--lock") == 0) {
			want_lock = 1;
		} else if (strncmp(argv[i], "--confine=", 10) == 0) {
			want_confine = 1;
			sscanf(argv[i] + 10, "%d,%d,%d,%d", &region_x, &region_y, &region_w, &region_h);
		} else if (strncmp(argv[i], "--hint=", 7) == 0) {
			want_hint = 1;
			sscanf(argv[i] + 7, "%lf,%lf", &hint_x, &hint_y);
		} else if (strncmp(argv[i], "--layer=", 8) == 0) {
			layer_namespace = argv[i] + 8;
		} else if (strncmp(argv[i], "--text-input=", 13) == 0) {
			want_text = 1;
			sscanf(argv[i] + 13, "%d,%d,%d,%d", &text_x, &text_y, &text_w, &text_h);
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
	if ((want_lock || want_confine) && (pointer == NULL || pointer_constraints == NULL)) {
		say("NO POINTER CONSTRAINTS\n");
	}
	if (relative_manager == NULL) {
		say("NO RELATIVE POINTER\n");
	}
	if (want_text && text_input_manager == NULL) {
		say("NO TEXT INPUT\n");
	}

	surface = wl_compositor_create_surface(compositor);
	if (layer_namespace != NULL) {
		if (layer_shell == NULL) {
			say("NO LAYER SHELL\n");
			return 2;
		}
		struct zwlr_layer_surface_v1 *layer = zwlr_layer_shell_v1_get_layer_surface(
			layer_shell, surface, NULL, ZWLR_LAYER_SHELL_V1_LAYER_TOP, layer_namespace);
		zwlr_layer_surface_v1_add_listener(layer, &layer_listener, NULL);
		zwlr_layer_surface_v1_set_size(layer, (uint32_t)width, (uint32_t)height);
		zwlr_layer_surface_v1_set_keyboard_interactivity(layer,
			ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
	} else {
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
	}
	if (want_inhibit && inhibit_manager != NULL) {
		struct zwp_keyboard_shortcuts_inhibitor_v1 *inhibitor =
			zwp_keyboard_shortcuts_inhibit_manager_v1_inhibit_shortcuts(
				inhibit_manager, surface, seat);
		zwp_keyboard_shortcuts_inhibitor_v1_add_listener(inhibitor,
			&inhibitor_listener, NULL);
	}
	if (want_text && text_input_manager != NULL) {
		text_input = zwp_text_input_manager_v3_get_text_input(text_input_manager, seat);
		zwp_text_input_v3_add_listener(text_input, &text_input_listener, NULL);
	}
	if (pointer != NULL && relative_manager != NULL) {
		struct zwp_relative_pointer_v1 *relative =
			zwp_relative_pointer_manager_v1_get_relative_pointer(relative_manager, pointer);
		zwp_relative_pointer_v1_add_listener(relative, &relative_listener, NULL);
	}
	if (pointer != NULL && pointer_constraints != NULL && want_lock) {
		locked_pointer = zwp_pointer_constraints_v1_lock_pointer(pointer_constraints,
			surface, pointer, NULL, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
		zwp_locked_pointer_v1_add_listener(locked_pointer, &locked_listener, NULL);
	} else if (pointer != NULL && pointer_constraints != NULL && want_confine) {
		struct wl_region *region = wl_compositor_create_region(compositor);
		wl_region_add(region, region_x, region_y, region_w, region_h);
		confined_pointer = zwp_pointer_constraints_v1_confine_pointer(pointer_constraints,
			surface, pointer, region, ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
		zwp_confined_pointer_v1_add_listener(confined_pointer, &confined_listener, NULL);
		wl_region_destroy(region);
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
