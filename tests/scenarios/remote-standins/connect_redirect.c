// An LD_PRELOAD shim for the remote scenarios: connect() to an IPv4 address and port goes to
// another one instead. The session program refuses an address that is this machine's own, and every
// address the scenarios can listen on is, so a stand-in is reached under a documentation address
// (192.0.2.0/24) that the shim sends to it.
//
//   CANVAS_CONNECT_REDIRECT="192.0.2.10:22=127.0.0.1:4100 192.0.2.10:5900=127.0.0.1:4101"
//
// Space-separated rules, each `from-address:from-port=to-address:to-port`. A connect that no rule
// names goes on as it was.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

// Fills `out` from "a.b.c.d:port"; 0 when `text` is not that.
static int parse_endpoint(const char *text, size_t length, struct sockaddr_in *out) {
	char copy[64];
	if (length == 0 || length >= sizeof copy) {
		return 0;
	}
	memcpy(copy, text, length);
	copy[length] = '\0';
	char *colon = strrchr(copy, ':');
	if (colon == NULL) {
		return 0;
	}
	*colon = '\0';
	memset(out, 0, sizeof *out);
	out->sin_family = AF_INET;
	out->sin_port = htons((unsigned short) atoi(colon + 1));
	return inet_pton(AF_INET, copy, &out->sin_addr) == 1;
}

// The address a connect to `target` goes to instead; 0 when no rule names it.
static int redirected(const struct sockaddr_in *target, struct sockaddr_in *to) {
	const char *rules = getenv("CANVAS_CONNECT_REDIRECT");
	while (rules != NULL && *rules != '\0') {
		const char *end = strchr(rules, ' ');
		size_t length = end != NULL ? (size_t) (end - rules) : strlen(rules);
		const char *equals = memchr(rules, '=', length);
		struct sockaddr_in from;
		if (equals != NULL && parse_endpoint(rules, (size_t) (equals - rules), &from)
				&& from.sin_addr.s_addr == target->sin_addr.s_addr && from.sin_port == target->sin_port
				&& parse_endpoint(equals + 1, length - (size_t) (equals + 1 - rules), to)) {
			return 1;
		}
		rules = end != NULL ? end + 1 : rules + length;
	}
	return 0;
}

int connect(int fd, const struct sockaddr *address, socklen_t length) {
	struct sockaddr_in to;
	if (address->sa_family == AF_INET && length >= sizeof(struct sockaddr_in)
			&& redirected((const struct sockaddr_in *) address, &to)) {
		return (int) syscall(SYS_connect, fd, (const struct sockaddr *) &to, (socklen_t) sizeof to);
	}
	return (int) syscall(SYS_connect, fd, address, length);
}
