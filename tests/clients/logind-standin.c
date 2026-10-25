// A stand-in for logind on the private system bus, for the scenarios: owns
// org.freedesktop.login1 and answers what the compositor asks of it at
// start (GetSessionByPID, the LidClosed property, a sleep-delay Inhibit),
// and reports on stdout:
//   READY                 the name is owned
//   SESSION <pid>         GetSessionByPID was asked for this pid
//   INHIBIT <ms>          a sleep delay was asked for, at this CLOCK_MONOTONIC time
//   INHIBIT replied       the delay was granted, after `--inhibit-delay-ms`
//   LID closed|open       LidClosed changed and PropertiesChanged was emitted
// SIGUSR1 closes the lid and SIGUSR2 opens it; `--lid-closed` starts it
// closed, and SIGTERM exits. The Inhibit reply is held back so a caller that
// waits for it can be told from one that does not.
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <systemd/sd-bus.h>
#include "client-common.h"

static const char *login1 = "org.freedesktop.login1";
static const char *manager_path = "/org/freedesktop/login1";
static const char *manager_iface = "org.freedesktop.login1.Manager";

static volatile sig_atomic_t want_closed, want_open, quit;
static int lid_closed;
static int inhibit_delay_ms = 1500;
static sd_bus_message *pending_inhibit;
static long long pending_due_ms;
static int inhibit_pipe[2] = {-1, -1};

static long long now_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int get_lid_closed(sd_bus *bus, const char *path, const char *interface,
		const char *property, sd_bus_message *reply, void *userdata, sd_bus_error *error) {
	return sd_bus_message_append(reply, "b", lid_closed);
}

static int get_session_by_pid(sd_bus_message *message, void *userdata, sd_bus_error *error) {
	uint32_t pid = 0;
	int ret = sd_bus_message_read(message, "u", &pid);
	if (ret < 0) {
		return ret;
	}
	say("SESSION %u\n", pid);
	return sd_bus_reply_method_return(message, "o", "/org/freedesktop/login1/session/_1");
}

static int inhibit(sd_bus_message *message, void *userdata, sd_bus_error *error) {
	say("INHIBIT %lld\n", now_ms());
	pending_inhibit = sd_bus_message_ref(message);
	pending_due_ms = now_ms() + inhibit_delay_ms;
	return 1;
}

static const sd_bus_vtable manager_vtable[] = {
	SD_BUS_VTABLE_START(0),
	SD_BUS_METHOD("GetSessionByPID", "u", "o", get_session_by_pid, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_METHOD("Inhibit", "ssss", "h", inhibit, SD_BUS_VTABLE_UNPRIVILEGED),
	SD_BUS_PROPERTY("LidClosed", "b", get_lid_closed, 0, SD_BUS_VTABLE_PROPERTY_EMITS_CHANGE),
	SD_BUS_VTABLE_END
};

static void handle_usr1(int signal) {
	want_closed = 1;
}

static void handle_usr2(int signal) {
	want_open = 1;
}

static void handle_term(int signal) {
	quit = 1;
}

static void set_lid(sd_bus *bus, int closed) {
	lid_closed = closed;
	sd_bus_emit_properties_changed(bus, manager_path, manager_iface, "LidClosed", NULL);
	say("LID %s\n", closed ? "closed" : "open");
}

int main(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--lid-closed") == 0) {
			lid_closed = 1;
		} else if (strcmp(argv[i], "--inhibit-delay-ms") == 0 && i + 1 < argc) {
			inhibit_delay_ms = atoi(argv[++i]);
		}
	}
	sd_bus *bus = NULL;
	int ret = sd_bus_open_system(&bus);
	if (ret < 0) {
		fprintf(stderr, "logind-standin: no system bus: %s\n", strerror(-ret));
		return 2;
	}
	ret = sd_bus_add_object_vtable(bus, NULL, manager_path, manager_iface, manager_vtable, NULL);
	if (ret < 0) {
		fprintf(stderr, "logind-standin: cannot publish the manager: %s\n", strerror(-ret));
		return 2;
	}
	ret = sd_bus_request_name(bus, login1, 0);
	if (ret < 0) {
		fprintf(stderr, "logind-standin: cannot own %s: %s\n", login1, strerror(-ret));
		return 2;
	}
	if (pipe(inhibit_pipe) < 0) {
		return 2;
	}
	signal(SIGUSR1, handle_usr1);
	signal(SIGUSR2, handle_usr2);
	signal(SIGTERM, handle_term);
	say("READY\n");

	while (!quit) {
		if (want_closed) {
			want_closed = 0;
			set_lid(bus, 1);
		}
		if (want_open) {
			want_open = 0;
			set_lid(bus, 0);
		}
		if (pending_inhibit != NULL && now_ms() >= pending_due_ms) {
			// logind hands over the write end of a pipe it keeps the read end of.
			sd_bus_reply_method_return(pending_inhibit, "h", inhibit_pipe[1]);
			sd_bus_message_unref(pending_inhibit);
			pending_inhibit = NULL;
			say("INHIBIT replied\n");
		}
		ret = sd_bus_process(bus, NULL);
		if (ret > 0) {
			continue;
		}
		if (ret < 0 && ret != -EINTR) {
			break;
		}
		ret = sd_bus_wait(bus, 20 * 1000);
		if (ret < 0 && ret != -EINTR) {
			break;
		}
	}
	sd_bus_flush_close_unref(bus);
	return 0;
}
