#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <sys/types.h>

#include "canvas/overview.h"

class Output;

// Where a window traced to a launch from the overview opens: the overview's
// target at the launch, at the zoom leaving into it rests at, on the output
// the launch was made on (whose bars inset it).
struct LaunchSpot {
	OverviewTarget target;
	double zoom = 1;
	std::string output;
};

// What a restore at login hands in with a launch: the saved app it
// relaunches, as the restore numbers them.
using RestoreToken = std::size_t;

// The launches that give a window its place: one from the overview, whose
// windows open in the overview's target, and one the restore at login made,
// whose windows take the saved app's places. Every window a launch's processes
// open within the launch's time (config::launch_trace_ms, and
// config::restore_launch_trace_ms for the restore's) traces to it, whatever
// has happened since. A window no launch can be traced to (one handed to an
// instance already running, one started over D-Bus) is placed by the usual
// rules.
class Launches {
public:
	// `pid` was started from `output`'s open overview; -1 (a failed spawn)
	// records nothing.
	void add(pid_t pid, const Output &output);
	// The spot of the overview launch `pid` descends from: the launched
	// process itself or one of its ancestors.
	std::optional<LaunchSpot> spot_for(pid_t pid);

	// `pid` was started by the restore at login for the saved app `token`
	// names; -1 records nothing.
	void add_restore(pid_t pid, RestoreToken token);
	// The token of the restore's launch `pid` descends from, as spot_for()
	// walks.
	std::optional<RestoreToken> restore_for(pid_t pid);

private:
	struct Launch {
		pid_t pid = 0;
		std::variant<LaunchSpot, RestoreToken> made;
		double expires_ms = 0;
	};
	// What the launch of kind `Made` that `pid` descends from holds.
	template <typename Made>
	std::optional<Made> trace(pid_t pid);

	std::vector<Launch> launches_;
};
