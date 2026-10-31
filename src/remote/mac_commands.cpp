#include "remote/mac_commands.h"

#include <optional>

#include "remote/sentences.h"

namespace remote {

namespace {

mac::Reply reply_of(const std::optional<std::string> &output) {
	if (!output) {
		return {false, "the command did not run"};
	}
	return mac::parse_reply(last_line(*output));
}

} // namespace

MacCommands::MacCommands(MacRunner &runner, MacCommandsEvents &events)
	: runner_(runner), events_(events) {}

void MacCommands::raise(int pid, std::int64_t window, std::function<bool()> wanted) {
	MacRunOptions options{.first = true};
	if (wanted) {
		// a raise asked for by an object that is gone is not wanted
		options.wanted = [token = life_.token(), wanted = std::move(wanted)] {
			return !token.expired() && wanted();
		};
	}
	run(mac::raise_command(pid, window), [this, window](const mac::Reply &reply) {
		events_.raise_answered(window, reply.ok);
	}, std::move(options));
}

void MacCommands::close(int pid, std::int64_t window) {
	run(mac::close_command(pid, window), [this, window](const mac::Reply &reply) {
		events_.close_answered(window, reply);
	});
}

void MacCommands::resize(int pid, std::int64_t window, int width, int height) {
	run(mac::resize_command(pid, window, width, height), [this, window](const mac::Reply &reply) {
		events_.resize_answered(window, reply);
	});
}

void MacCommands::run(const mac::Command &command, std::function<void(const mac::Reply &)> answered,
		MacRunOptions options) {
	runner_.run(command.line, command.input,
		[token = life_.token(), answered = std::move(answered)](std::optional<std::string> output) {
			if (token.expired()) {
				return;
			}
			answered(reply_of(output));
		}, std::move(options));
}

} // namespace remote
