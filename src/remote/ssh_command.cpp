#include "remote/ssh_command.h"

#include <glib.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <span>

#include "remote/sentences.h"

namespace remote {

namespace {

constexpr std::size_t control_name_length = 16;

// What every ssh the session runs is told: nothing ever asks a question, and the connection
// comes up in a bounded time and is noticed when it goes silent.
const char *const batch[] = {"-o", "BatchMode=yes", "-o", "ConnectTimeout=10"};
const char *const keepalive[] = {"-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=3"};

void append(std::vector<std::string> &argv, std::span<const char *const> words) {
	argv.insert(argv.end(), words.begin(), words.end());
}

void add_login(std::vector<std::string> &argv, const SshTarget &target) {
	if (target.port != 0) {
		argv.insert(argv.end(), {"-p", std::to_string(target.port)});
	}
	argv.insert(argv.end(), {"-l", target.user});
}

// A client of the master: it never becomes one, and takes no terminal.
std::vector<std::string> client_argv(const SshTarget &target) {
	std::vector<std::string> argv{"ssh", "-T", "-o", "ControlMaster=no", "-o",
		"ControlPath=" + target.control_path};
	append(argv, batch);
	add_login(argv, target);
	return argv;
}

std::vector<std::string_view> lines_of(std::string_view text) {
	std::vector<std::string_view> lines;
	while (!text.empty()) {
		const std::size_t end = text.find('\n');
		std::string_view line = text.substr(0, end);
		text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
		while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) {
			line.remove_suffix(1);
		}
		while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) {
			line.remove_prefix(1);
		}
		if (!line.empty()) {
			lines.push_back(line);
		}
	}
	return lines;
}

// ssh's own words for a refusal: without the `user@host: ` it puts before them and the full stop
// it ends them with, as the other sentences have none.
std::string refusal_words(std::string_view line) {
	const std::size_t colon = line.find(": ");
	if (colon != std::string_view::npos && line.substr(0, colon).contains('@')
			&& !line.substr(0, colon).contains(' ')) {
		line.remove_prefix(colon + 2);
	}
	if (line.ends_with('.')) {
		line.remove_suffix(1);
	}
	return std::string(line);
}

} // namespace

std::string control_path(const std::string &directory, std::string_view id) {
	char *digest = g_compute_checksum_for_string(G_CHECKSUM_SHA1, id.data(), static_cast<gssize>(id.size()));
	const std::string name(digest, control_name_length);
	g_free(digest);
	return std::format("{}/{}.ssh", directory, name);
}

std::vector<std::string> master_argv(const SshTarget &target) {
	std::vector<std::string> argv{"ssh", "-M", "-N", "-T", "-o", "ControlMaster=yes", "-o",
		"ControlPersist=no", "-o", "ControlPath=" + target.control_path, "-o",
		"ClearAllForwardings=yes"};
	append(argv, batch);
	append(argv, keepalive);
	add_login(argv, target);
	argv.push_back(target.host);
	return argv;
}

std::vector<std::string> tunnel_argv(const SshTarget &target, std::string_view forward) {
	std::vector<std::string> argv = client_argv(target);
	argv.insert(argv.end(), {"-W", std::string(forward), target.host});
	return argv;
}

std::vector<std::string> command_argv(const SshTarget &target, std::string_view command) {
	std::vector<std::string> argv = client_argv(target);
	argv.insert(argv.end(), {target.host, std::string(command)});
	return argv;
}

std::string ssh_failure(std::string_view error_text, std::string_view address, int exit_status) {
	const std::vector<std::string_view> lines = lines_of(error_text);
	auto find = [&lines](std::string_view needle) -> std::string_view {
		const auto line = std::ranges::find_if(lines, [needle](std::string_view text) {
			return text.contains(needle);
		});
		return line != lines.end() ? *line : std::string_view();
	};
	if (!find("Could not resolve hostname").empty()) {
		return unreachable_sentence(address, "the name does not resolve");
	}
	if (const std::string_view line = find("connect to host"); !line.empty()) {
		return unreachable_sentence(address, bounded_line(words_after_colon(line), max_reason_bytes));
	}
	if (!find("administratively prohibited").empty()) {
		return unreachable_sentence(address, "Remote Login does not allow the tunnel to Screen Sharing");
	}
	if (!find("open failed").empty()) {
		return unreachable_sentence(address, "Screen Sharing does not answer on the Mac");
	}
	if (lines.empty()) {
		return std::format("Remote Login refused the connection: ssh ended with status {}", exit_status);
	}
	return std::format("Remote Login refused the connection: {}",
		bounded_line(refusal_words(lines.back()), max_reason_bytes));
}

} // namespace remote
