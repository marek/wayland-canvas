#include "remote/state_reporter.h"

#include <unistd.h>

#include <chrono>
#include <cstdio>

namespace remote {

StateReporter::StateReporter(std::string directory, std::string id)
	: directory_(std::move(directory)), id_(std::move(id)) {}

void StateReporter::connecting() {
	state_ = {
		.state = State::connecting,
		.reason = {},
		.pid = getpid(),
		.since = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()),
	};
	write();
}

void StateReporter::connected(std::string note) {
	state_.state = State::connected;
	state_.reason = std::move(note);
	write();
}

void StateReporter::ended(std::string reason) {
	state_.state = State::ended;
	state_.reason = std::move(reason);
	write();
}

void StateReporter::write() {
	if (!write_state(directory_, id_, state_)) {
		std::fprintf(stderr, "wayland-canvas-remote: cannot write the state file of %s in %s\n",
			id_.c_str(), directory_.c_str());
	}
}

} // namespace remote
