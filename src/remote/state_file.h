#pragma once

#include <sys/types.h>

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

// A session's state file, `$XDG_RUNTIME_DIR/wayland-canvas-remote/<id>.json`
// (docs/intents/apps/remote-desktops.md): the session writes it whole and renames it into
// place, and the Remote page reads it. Nothing here links wlroots.
namespace remote {

enum class State { connecting, connected, ended };

struct SessionState {
	State state = State::connecting;
	// The sentence the account's row shows; set when the state is ended
	std::string reason;
	pid_t pid = 0;
	std::chrono::sys_seconds since;

	bool operator==(const SessionState &) const = default;
};

// $XDG_RUNTIME_DIR/wayland-canvas-remote; empty when $XDG_RUNTIME_DIR is not an absolute path.
std::string runtime_directory();

// Makes `directory` (one level, in an existing runtime directory) readable by its owner only,
// whether it exists or not; false when it cannot be made, is not a directory, is not the
// caller's or cannot be restricted.
bool make_runtime_directory(const std::string &directory);

// `<directory>/<id>.json` and `<directory>/<id>.lock`; empty when `id` is not a valid account
// id, so no id leaves the directory.
std::string state_path(const std::string &directory, std::string_view id);
std::string lock_path(const std::string &directory, std::string_view id);

// The file's one line of JSON, and the state it holds; null when the text is not a state.
std::string state_text(const SessionState &state);
std::optional<SessionState> parse_state(std::string_view text);

// What a reader shows: a connecting or connected state whose process is gone is ended, with
// the reason "The session stopped".
SessionState as_read(SessionState state, bool pid_alive);

// Whether a process with this id exists.
bool pid_alive(pid_t pid);

// Writes the account's state file whole, in a temporary file renamed over it, making
// `directory` when it is missing; false, with the old file untouched, when a step fails.
bool write_state(const std::string &directory, std::string_view id, const SessionState &state);

// Reads the account's state file by as_read's rule; null when there is no file or it holds no state.
std::optional<SessionState> read_state(const std::string &directory, std::string_view id);

} // namespace remote
