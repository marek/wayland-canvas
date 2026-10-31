#pragma once

#include <string>
#include <string_view>
#include <vector>

// The ssh the session runs (docs/intents/apps/remote-desktops.md, Reaching a Mac): one connection
// to the Mac's Remote Login, the user's own keys and config, that carries the Screen Sharing
// tunnel unless the account connects directly, and every command the session runs there.
namespace remote {

struct SshTarget {
	std::string user;
	// The host without brackets; never starts with '-'
	std::string host;
	// The port to ssh to; 0 leaves it to the user's own config
	int port = 0;
	// The master's control socket
	std::string control_path;
};

// The master's control socket under `directory`, named from the account's id by a short hash, so
// no id makes a path a unix socket cannot have.
std::string control_path(const std::string &directory, std::string_view id);

// ssh as the connection's master: no command, no terminal, in the foreground until it is ended.
// BatchMode, so nothing ever asks a question; the Mac's host key and keys are the user's own.
std::vector<std::string> master_argv(const SshTarget &target);

// ssh over the master's connection, standard input and output piped to `forward` on the Mac
// (`host:port`), which is how RFB reaches Screen Sharing.
std::vector<std::string> tunnel_argv(const SshTarget &target, std::string_view forward);

// ssh over the master's connection, running `command` on the Mac.
std::vector<std::string> command_argv(const SshTarget &target, std::string_view command);

// The sentence an ssh that failed to connect, or a tunnel that failed to open, gives the row,
// from what it printed on stderr and how it ended. `address` is the account's address as written.
// The words of that stderr that the Mac chose, such as an sshd banner's last line, are
// bounded_line() to max_reason_bytes.
std::string ssh_failure(std::string_view error_text, std::string_view address, int exit_status);

} // namespace remote
