// Unit tests for the session's words and commands: the sentences the state file and the
// notifications carry (src/remote/sentences.cpp, ssh_failure), the ssh command lines
// (src/remote/ssh_command.cpp) and the check that an address is this machine
// (src/remote/own_address.cpp). Run via `meson test` (test 'remote-session-text').

#include <algorithm>
#include <string>
#include <vector>

#include "check.h"
#include "remote/check_text.h"
#include "remote/mac/scripts.h"
#include "remote/own_address.h"
#include "remote/sentences.h"
#include "remote/ssh_command.h"

namespace {

using unit::check;
using namespace remote;

using Words = std::vector<std::string>;

bool has(const Words &argv, const std::string &word) {
	return std::ranges::find(argv, word) != argv.end();
}

void the_last_line_has_no_space_and_no_full_stop() {
	check(last_line("first\nsecond line.\n") == "second line", "the last line, without its full stop");
	check(last_line("  only  ") == "only", "surrounding space goes");
	check(last_line("").empty(), "nothing in, nothing out");
}

void words_after_the_last_colon_go_on_a_sentence() {
	check(words_after_colon("ssh: connect to host 192.0.2.10 port 22: Connection timed out")
			== "connection timed out", "the words after the last colon, in lower case");
	check(words_after_colon("Network is unreachable.") == "network is unreachable", "no colon: the whole line");
	check(words_after_colon("host: ECONNREFUSED") == "ECONNREFUSED", "a code keeps its case");
}

void a_dropped_connection_names_the_address() {
	check(dropped_sentence("192.0.2.10", "") == "The connection to 192.0.2.10 dropped", "with nothing more to say");
	check(dropped_sentence("192.0.2.10", "x\nConnection reset by peer.\n")
			== "The connection to 192.0.2.10 dropped: Connection reset by peer", "with the last line of what was said");
	check(unreachable_sentence("mac.local", "the name does not resolve")
			== "mac.local cannot be reached: the name does not resolve", "an unreachable address");
	check(capitalized("the window") == "The window", "a clause starts a sentence");
}

void a_refused_close_gives_the_reason_and_the_grant() {
	check(close_refused_sentence(R"("Documents" of Finder)", "the window has no close button")
			== R"(The Mac did not close "Documents" of Finder: the window has no close button)",
		"the window and the Mac's reason");
	const std::string sentence = close_refused_sentence(R"("Todo" of Notes)", mac::accessibility_refusal);
	check(sentence.starts_with(R"(The Mac did not close "Todo" of Notes: Accessibility is not granted to the SSH side. )")
			&& sentence.ends_with(accessibility_steps()),
		"a refusal for want of Accessibility carries the steps the check gives");
}

void ssh_failures_say_what_failed() {
	check(ssh_failure("ssh: Could not resolve hostname mac.local: Name or service not known", "mac.local", 255)
			== "mac.local cannot be reached: the name does not resolve", "a name that does not resolve");
	check(ssh_failure("ssh: connect to host 192.0.2.10 port 22: Connection refused", "192.0.2.10", 255)
			== "192.0.2.10 cannot be reached: connection refused", "a port that refuses");
	check(ssh_failure("channel 2: open failed: connect failed: Connection refused", "192.0.2.10", 255)
			== "192.0.2.10 cannot be reached: Screen Sharing does not answer on the Mac", "a tunnel that cannot open");
	check(ssh_failure("channel 2: open failed: administratively prohibited: open failed", "192.0.2.10", 255)
			== "192.0.2.10 cannot be reached: Remote Login does not allow the tunnel to Screen Sharing",
		"a tunnel the Mac forbids");
	check(ssh_failure("marek@192.0.2.10: Permission denied (publickey).", "192.0.2.10", 255)
			== "Remote Login refused the connection: Permission denied (publickey)", "keys that are refused");
	check(ssh_failure("", "192.0.2.10", 255)
			== "Remote Login refused the connection: ssh ended with status 255", "ssh saying nothing");
}

void the_commands_run_over_one_master() {
	const SshTarget target{"marek", "192.0.2.10", 2222, "/run/user/1000/wayland-canvas-remote/x.ssh"};
	const Words master = master_argv(target);
	check(has(master, "ControlMaster=yes") && has(master, "BatchMode=yes") && has(master, "ControlPath=" + target.control_path),
		"the master asks nothing and owns the control socket");
	check(has(master, "-N") && has(master, "-T"), "it runs no command and takes no terminal");
	check(has(master, "2222") && has(master, "marek") && master.back() == "192.0.2.10", "the port, the user and the host");

	const Words tunnel = tunnel_argv(target, "localhost:5900");
	check(has(tunnel, "ControlMaster=no") && has(tunnel, "ControlPath=" + target.control_path),
		"a tunnel goes over the master");
	check(has(tunnel, "-W") && has(tunnel, "localhost:5900"), "to Screen Sharing on the Mac");

	const Words command = command_argv(target, "pbpaste");
	check(command.back() == "pbpaste" && has(command, "ControlMaster=no"), "a command goes over the master too");
	check(!has(command, "-M"), "and never becomes a master");

	const SshTarget plain{"marek", "mac.local", 0, "/x.ssh"};
	check(!has(master_argv(plain), "-p"), "no port leaves it to the user's own config");
}

void a_control_path_is_short_and_stable() {
	const std::string a = control_path("/run/user/1000/wayland-canvas-remote", "mac-mini");
	check(a == control_path("/run/user/1000/wayland-canvas-remote", "mac-mini"), "the same id, the same path");
	check(a != control_path("/run/user/1000/wayland-canvas-remote", "studio"), "another id, another path");
	check(a.starts_with("/run/user/1000/wayland-canvas-remote/") && a.ends_with(".ssh"), "under the directory, as .ssh");
	check(a.size() < 100, "short enough for a unix socket");
}

void an_address_is_this_machine() {
	const Words machine{"192.168.1.5", "10.0.0.7"};
	check(is_machine_address("127.0.0.1", machine) && is_machine_address("::1", machine), "loopback");
	check(is_machine_address("fe80::1", machine) && is_machine_address("fe80::1%lo0", machine), "the loopback's link-local address");
	check(is_machine_address("192.168.1.5", machine), "an address of an interface");
	check(!is_machine_address("192.168.1.6", machine) && !is_machine_address("192.0.2.10", machine), "another is not");
	check(!is_machine_address("not an address", machine), "text that is no address is not");
}

void a_host_that_is_this_machine_says_so() {
	const Words machine{"192.168.1.5"};
	check(machine_sentence("127.0.0.1", Words{"127.0.0.1"}, machine)
			== "127.0.0.1 is this machine, not the Mac: use the Mac's IP address", "an address written as such");
	check(machine_sentence("localhost", Words{"::1", "127.0.0.1"}, machine)
			== "localhost resolves to ::1, which is this machine, not the Mac: use the Mac's IP address",
		"a name names what it resolved to");
	check(!machine_sentence("mac.local", Words{"127.0.0.1", "192.0.2.10"}, machine),
		"one address that is not this machine's is the Mac");
	check(!machine_sentence("mac.local", Words{}, machine), "nothing resolved says nothing");
}

} // namespace

int main() {
	the_last_line_has_no_space_and_no_full_stop();
	words_after_the_last_colon_go_on_a_sentence();
	a_dropped_connection_names_the_address();
	a_refused_close_gives_the_reason_and_the_grant();
	ssh_failures_say_what_failed();
	the_commands_run_over_one_master();
	a_control_path_is_short_and_stable();
	an_address_is_this_machine();
	a_host_that_is_this_machine_says_so();
	return unit::summary();
}
