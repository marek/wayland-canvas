// Unit tests for the session's words and commands: the sentences the state file and the
// notifications carry (src/remote/sentences.cpp, ssh_failure, src/remote/notifier.cpp), the ssh command lines
// (src/remote/ssh_command.cpp) and the check that an address is this machine
// (src/remote/own_address.cpp). Run via `meson test` (test 'remote-session-text').

#include <glib.h>

#include <algorithm>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "remote/check_text.h"
#include "remote/mac/scripts.h"
#include "remote/notifier.h"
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

void a_refused_close_carries_a_clean_bounded_reason() {
	const std::string window = R"("Todo" of Notes)";
	check(close_refused_sentence(window, "no\x1b[31m close \xc2\x9b"
				"button") == R"(The Mac did not close "Todo" of Notes: no[31m close button)",
		"an ESC sequence and a C1 character are not in the sentence");
	check(close_refused_sentence(window, "<b>no</b> & more")
			== R"(The Mac did not close "Todo" of Notes: <b>no</b> & more)",
		"markup is the notifier's to escape, not the sentence's");
	check(close_refused_sentence(window, std::string(10000, 'r'))
			== std::format("The Mac did not close {}: {}", window, std::string(max_reason_bytes, 'r')),
		"a 10000-byte reason is cut to max_reason_bytes");
	const std::string straddling = std::string(max_reason_bytes - 1, 'r') + "\xc3\xa9" "tail";
	check(close_refused_sentence(window, straddling)
			== std::format("The Mac did not close {}: {}", window, std::string(max_reason_bytes - 1, 'r')),
		"a character straddling the cut goes whole");
	const std::string refusal(mac::accessibility_refusal);
	check(close_refused_sentence(window, refusal).ends_with(accessibility_steps())
			&& !close_refused_sentence(window, refusal + "\x1b").ends_with(accessibility_steps()),
		"the grant follows the refusal the Mac's script gives, not what cleaning makes of another reason");
}

void the_macs_words_in_a_check_are_clean_and_bounded() {
	check(window_words("Finder", "Documents") == R"("Documents" of Finder)", "a title and its app");
	check(window_words("Finder", "x\x1b]0;owned\x07y\xc2\x9b"
				"2Jz") == R"("x]0;ownedy2Jz" of Finder)",
		"a title loses its ESC and C1 characters");
	check(window_words("Fin\x1b"
				"der", "") == "a window of Finder", "an app loses them too");
	check(window_words("Finder", "\x1b\x07\xc2\x85") == "a window of Finder", "a title of nothing but controls is none");
	check(window_words("Finder", "<a href=\"https://example.invalid\">Sign in</a> & more")
			== R"("<a href="https://example.invalid">Sign in</a> & more" of Finder)",
		"markup is the notifier's to escape, not the words'");
	const std::string limit(max_window_word_bytes, 'x');
	check(window_words(std::string(10000, 'a'), std::string(10000, 'x'))
			== std::format("\"{}\" of {}", limit, std::string(max_window_word_bytes, 'a')),
		"a 10000-byte title and a 10000-byte app are each cut to max_window_word_bytes");
	const std::string almost(max_window_word_bytes - 1, 'x');
	check(window_words("Finder", almost + "\xe6\x97\xa5") == "\"" + almost + "\" of Finder",
		"a character straddling the cut goes whole");

	const CheckPart hostile{"raise", "Raise", false, false, "a\x1b]0;x\x07" "b\xc2\x9b" "2Jc", "f\x1b" "g"};
	check(part_line(hostile) == R"({"part":"raise","ok":false,"label":"Raise","detail":"a]0;xb2Jc","fix":"fg"})",
		"a line's detail and fix lose their control characters");
	const CheckPart long_text{"raise", "Raise", false, false, std::string(10000, 'd'), std::string(10000, 'f')};
	check(part_line(long_text) == std::format(R"({{"part":"raise","ok":false,"label":"Raise","detail":"{}","fix":"{}"}})",
				std::string(max_check_text_bytes, 'd'), std::string(max_check_text_bytes, 'f')),
		"a line's detail and fix are each cut to max_check_text_bytes");
	const std::string refused = raise_refused(window_words("Finder", "T"), std::string(10000, 'r') + "\x1b").detail;
	check(refused == std::format("The Mac refused to bring \"T\" of Finder to the front: {}",
			std::string(max_reason_bytes, 'r')),
		"a refused raise's reason is cut to max_reason_bytes");
	const std::string line = part_line(raise_refused("a window of Finder", "no\x1b[2Jway\xc2\x9b"
		"!"));
	check(line.find("no[2Jway!") != std::string::npos && line.find("\\u001b") == std::string::npos
			&& line.find("\xc2\x9b") == std::string::npos,
		"a refused raise's line has the reason without its ESC and C1 characters");
}

// What a hostile sshd prints last: an escape sequence, two bytes that are not UTF-8 and 10 000
// bytes of text.
const std::string banner = "\x1b[31mDenied\x1b]0;pwned\x07 \xff\xfe " + std::string(10000, 'x');
// The same line as a reason carries it: the first max_reason_bytes of it, clean.
const std::string banner_words = ("[31mDenied]0;pwned \xef\xbf\xbd\xef\xbf\xbd " + std::string(10000, 'x')).substr(0, max_reason_bytes);

void an_sshd_banner_in_a_reason_is_clean_and_bounded() {
	check(ssh_failure("Authenticated to x.\n" + banner + "\n", "192.0.2.10", 255)
			== "Remote Login refused the connection: " + banner_words,
		"the last line of ssh's stderr loses its ESC sequence, its invalid bytes are replaced and it is cut");
	check(ssh_failure("ssh: connect to host 192.0.2.10 port 22: \x1b[31mConnection refused\x1b[0m \xff", "192.0.2.10", 255)
			== "192.0.2.10 cannot be reached: [31mConnection refused[0m \xef\xbf\xbd",
		"the words after a connect failure's colon are cleaned too");
	check(ssh_failure(std::string(max_reason_bytes - 1, 'x') + "\xc3\xa9" "tail", "192.0.2.10", 255)
			== "Remote Login refused the connection: " + std::string(max_reason_bytes - 1, 'x'),
		"a character straddling the cut goes whole");
	check(dropped_sentence("192.0.2.10", "x\n" + banner + "\n")
			== "The connection to 192.0.2.10 dropped: " + banner_words,
		"a dropped connection's last line is cleaned and cut the same");
	check(dropped_sentence("192.0.2.10", "\x1b\x07\xc2\x85") == "The connection to 192.0.2.10 dropped",
		"a last line of nothing but controls says nothing");
	const std::string sentence = ssh_failure(banner, "192.0.2.10", 255);
	check(g_utf8_validate(sentence.data(), static_cast<gssize>(sentence.size()), nullptr),
		"the sentence is UTF-8 a JSON writer and GLib take");
	check(last_line("x\n" + banner + "\n") == banner,
		"last_line, which the check reads its reply with, keeps the whole line");

	check(bounded_line("a\xff" "b", 10) == "a\xef\xbf\xbd" "b", "bounded_line replaces invalid UTF-8");
	check(bounded_line("a\xff", 3) == "a", "and the cut never splits the replacement character");
}

void a_notification_takes_text_that_is_not_utf8() {
	GVariant *arguments = notify_arguments("Mac \xff", "Denied \xfe & <b>\xc3");
	check(arguments != nullptr, "the Notify arguments are made from text that is not UTF-8");
	if (arguments == nullptr) {
		return;
	}
	g_variant_ref_sink(arguments);
	const char *summary = nullptr;
	const char *body = nullptr;
	g_variant_get_child(arguments, 3, "&s", &summary);
	g_variant_get_child(arguments, 4, "&s", &body);
	check(std::string_view(summary) == "Mac \xef\xbf\xbd", "the summary's invalid byte is replaced");
	check(std::string_view(body) == "Denied \xef\xbf\xbd &amp; &lt;b&gt;\xef\xbf\xbd",
		"so is the body's, and its markup is escaped");
	g_variant_unref(arguments);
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
	a_refused_close_carries_a_clean_bounded_reason();
	the_macs_words_in_a_check_are_clean_and_bounded();
	an_sshd_banner_in_a_reason_is_clean_and_bounded();
	a_notification_takes_text_that_is_not_utf8();
	ssh_failures_say_what_failed();
	the_commands_run_over_one_master();
	a_control_path_is_short_and_stable();
	an_address_is_this_machine();
	a_host_that_is_this_machine_says_so();
	return unit::summary();
}
