// A stand-in for logind on the private system bus, for the scenarios: owns
// org.freedesktop.login1 and answers what the compositor asks of it at
// start (GetSessionByPID, the LidClosed property, a sleep-delay Inhibit and a
// shutdown-delay Inhibit), and reports on stdout:
//   READY                 the name is owned
//   SESSION <pid>         GetSessionByPID was asked for this pid
//   INHIBIT <ms>          a sleep delay was asked for, at this CLOCK_MONOTONIC time
//   INHIBIT replied       the delay was granted, after `--inhibit-delay-ms`
//   LID closed|open       LidClosed changed and PropertiesChanged was emitted
//   SHUTDOWN granted      a shutdown delay was asked for and a descriptor handed over
//   SHUTDOWN prepare      PrepareForShutdown(true) was emitted
//   SHUTDOWN cancel       PrepareForShutdown(false) was emitted
//   SHUTDOWN released <n> the compositor closed a shutdown delay's descriptor; <n> is the
//                         size of the `--file-at-release` file at that moment, -1 when
//                         it is not there or none was named
// SIGUSR1 closes the lid and SIGUSR2 opens it; SIGRTMIN emits
// PrepareForShutdown(true) and SIGRTMIN+1 emits PrepareForShutdown(false);
// `--lid-closed` starts the lid closed, and SIGTERM exits. The sleep Inhibit's
// reply is held back so a caller that waits for it can be told from one that
// does not; the shutdown Inhibit is answered at once, with the write end of a
// pipe whose read end the stand-in watches for the compositor to close it.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <systemd/sd-bus.h>
#include "client-common.h"

#define MAX_SHUTDOWN_LOCKS 4

static const char *login1 = "org.freedesktop.login1";
static const char *manager_path = "/org/freedesktop/login1";
static const char *manager_iface = "org.freedesktop.login1.Manager";

static volatile sig_atomic_t want_closed, want_open, want_prepare, want_cancel, quit;
static int lid_closed;
static int inhibit_delay_ms = 1500;
static sd_bus_message *pending_inhibit;
static long long pending_due_ms;
static int inhibit_pipe[2] = {-1, -1};
// The read ends of the shutdown delays handed out: closed on the compositor's
// side when each reads as hung up.
static int shutdown_locks[MAX_SHUTDOWN_LOCKS] = {-1, -1, -1, -1};
static const char *file_at_release;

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

static int grant_shutdown(sd_bus_message *message, sd_bus_error *error) {
	int slot = -1;
	for (int i = 0; i < MAX_SHUTDOWN_LOCKS; i++) {
		if (shutdown_locks[i] < 0) {
			slot = i;
			break;
		}
	}
	int ends[2];
	if (slot < 0 || pipe2(ends, O_CLOEXEC) < 0) {
		return sd_bus_error_setf(error, SD_BUS_ERROR_FAILED, "no shutdown delay to give");
	}
	shutdown_locks[slot] = ends[0];
	int ret = sd_bus_reply_method_return(message, "h", ends[1]);
	// The reply carries its own copy: the compositor's is the last one left.
	close(ends[1]);
	say("SHUTDOWN granted\n");
	return ret;
}

static int inhibit(sd_bus_message *message, void *userdata, sd_bus_error *error) {
	const char *what = NULL, *who = NULL, *why = NULL, *mode = NULL;
	int ret = sd_bus_message_read(message, "ssss", &what, &who, &why, &mode);
	if (ret < 0) {
		return ret;
	}
	if (strcmp(mode, "delay") != 0) {
		return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS, "only delay locks are given");
	}
	if (strcmp(what, "shutdown") == 0) {
		return grant_shutdown(message, error);
	}
	if (strcmp(what, "sleep") != 0) {
		return sd_bus_error_setf(error, SD_BUS_ERROR_INVALID_ARGS, "no delay on %s", what);
	}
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
	SD_BUS_SIGNAL("PrepareForShutdown", "b", 0),
	SD_BUS_VTABLE_END
};

static void handle_usr1(int signal) {
	want_closed = 1;
}

static void handle_usr2(int signal) {
	want_open = 1;
}

static void handle_prepare(int signal) {
	want_prepare = 1;
}

static void handle_cancel(int signal) {
	want_cancel = 1;
}

static void handle_term(int signal) {
	quit = 1;
}

static void set_lid(sd_bus *bus, int closed) {
	lid_closed = closed;
	sd_bus_emit_properties_changed(bus, manager_path, manager_iface, "LidClosed", NULL);
	say("LID %s\n", closed ? "closed" : "open");
}

static void prepare_for_shutdown(sd_bus *bus, int shutting_down) {
	sd_bus_emit_signal(bus, manager_path, manager_iface, "PrepareForShutdown", "b",
		shutting_down);
	say("SHUTDOWN %s\n", shutting_down ? "prepare" : "cancel");
}

static long long size_of_file_at_release(void) {
	struct stat info;
	if (file_at_release == NULL || stat(file_at_release, &info) < 0) {
		return -1;
	}
	return (long long)info.st_size;
}

// A write end that is gone reads as a hang-up on the read end.
static void report_released_locks(void) {
	for (int i = 0; i < MAX_SHUTDOWN_LOCKS; i++) {
		struct pollfd watched = {.fd = shutdown_locks[i], .events = 0};
		if (shutdown_locks[i] < 0 || poll(&watched, 1, 0) <= 0 || !(watched.revents & POLLHUP)) {
			continue;
		}
		say("SHUTDOWN released %lld\n", size_of_file_at_release());
		close(shutdown_locks[i]);
		shutdown_locks[i] = -1;
	}
}

// Waits for the bus, a hang-up on a shutdown delay, or a signal, for at most
// 20 ms: the held-back reply of the sleep delay is due on that clock.
static int wait_for_work(sd_bus *bus) {
	struct pollfd watched[1 + MAX_SHUTDOWN_LOCKS];
	int count = 0;
	int events = sd_bus_get_events(bus);
	if (events < 0) {
		return events;
	}
	watched[count++] = (struct pollfd){.fd = sd_bus_get_fd(bus), .events = (short)events};
	for (int i = 0; i < MAX_SHUTDOWN_LOCKS; i++) {
		if (shutdown_locks[i] >= 0) {
			watched[count++] = (struct pollfd){.fd = shutdown_locks[i], .events = 0};
		}
	}
	return poll(watched, count, 20) < 0 && errno != EINTR ? -errno : 0;
}

int main(int argc, char **argv) {
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--lid-closed") == 0) {
			lid_closed = 1;
		} else if (strcmp(argv[i], "--inhibit-delay-ms") == 0 && i + 1 < argc) {
			inhibit_delay_ms = atoi(argv[++i]);
		} else if (strcmp(argv[i], "--file-at-release") == 0 && i + 1 < argc) {
			file_at_release = argv[++i];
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
	signal(SIGRTMIN, handle_prepare);
	signal(SIGRTMIN + 1, handle_cancel);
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
		if (want_prepare) {
			want_prepare = 0;
			prepare_for_shutdown(bus, 1);
		}
		if (want_cancel) {
			want_cancel = 0;
			prepare_for_shutdown(bus, 0);
		}
		report_released_locks();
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
		ret = wait_for_work(bus);
		if (ret < 0) {
			break;
		}
	}
	sd_bus_flush_close_unref(bus);
	return 0;
}
