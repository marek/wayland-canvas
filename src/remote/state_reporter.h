#pragma once

#include <string>

#include "remote/state_file.h"

namespace remote {

// A session's state file as the session moves through its life: connecting from its start, then
// connected, then ended with the sentence the account's row shows. A write that fails is said on
// stderr and the session goes on.
class StateReporter {
public:
	StateReporter(std::string directory, std::string id);

	// The session has started: connecting, this process's id, now.
	void connecting();
	// The first picture is up. `note` is what the row says of the session meanwhile, empty for
	// nothing; it may be changed by calling this again.
	void connected(std::string note);
	void ended(std::string reason);

private:
	void write();

	std::string directory_;
	std::string id_;
	SessionState state_;
};

} // namespace remote
