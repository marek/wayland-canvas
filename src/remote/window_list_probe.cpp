#include "remote/window_list_probe.h"

#include "remote/mac/scripts.h"

namespace remote {

namespace {

// A script that prints nothing and never ends would hold the check forever.
constexpr unsigned deadline_ms = 20000;

} // namespace

WindowListProbe::WindowListProbe(Children &children, const SshTarget &target, Done done)
	: done_(std::move(done)) {
	deadline_.after(deadline_ms, [this] {
		finish({std::nullopt, "the script printed nothing in time", -1});
	});
	const mac::Command script = mac::window_list_command();
	command_ = std::make_unique<LineCommand>(children, command_argv(target, script.line), script.input, *this);
}

// An empty line is the script saying it is still there.
void WindowListProbe::line(std::string text) {
	if (!text.empty()) {
		finish({std::move(text), {}, 0});
	}
}

void WindowListProbe::ended(std::string error_text, int exit_status) {
	finish({std::nullopt, std::move(error_text), exit_status});
}

void WindowListProbe::finish(Outcome outcome) {
	if (finished_) {
		return;
	}
	finished_ = true;
	deadline_.cancel();
	done_(std::move(outcome));
}

} // namespace remote
