// Unit tests for src/remote/state_file.cpp: the session's state file, written whole and
// renamed, and read back by the dead-pid rule. Files live under
// $CANVAS_TMP/unit/remote-state-file. Run via `meson test` (test 'remote-state-file').

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>

#include "check.h"
#include "core/fs.h"
#include "remote/state_file.h"

namespace {

using unit::check;
using namespace remote;
namespace fsys = std::filesystem;

std::string root;

SessionState state_of(State state, std::string reason = {}, pid_t pid = 4242) {
	return {
		.state = state,
		.reason = std::move(reason),
		.pid = pid,
		.since = std::chrono::sys_days{std::chrono::year{2026} / 10 / 30}
			+ std::chrono::hours{15} + std::chrono::minutes{4} + std::chrono::seconds{5},
	};
}

// The names in `directory`.
std::set<std::string> names(const std::string &directory) {
	std::set<std::string> found;
	for (const auto &entry : fsys::directory_iterator(directory)) {
		found.insert(entry.path().filename().string());
	}
	return found;
}

mode_t mode_of(const std::string &path) {
	struct stat info{};
	return stat(path.c_str(), &info) == 0 ? info.st_mode & 07777 : 0;
}

// A process id that no process has: a child that has been waited for.
pid_t dead_pid() {
	const pid_t child = fork();
	if (child == 0) {
		_exit(0);
	}
	waitpid(child, nullptr, 0);
	return child;
}

void test_runtime_directory() {
	setenv("XDG_RUNTIME_DIR", "/run/user/1000", 1);
	check(runtime_directory() == "/run/user/1000/wayland-canvas-remote");
	setenv("XDG_RUNTIME_DIR", "run", 1);
	check(runtime_directory().empty(), "a relative runtime directory");
	setenv("XDG_RUNTIME_DIR", "", 1);
	check(runtime_directory().empty());
	unsetenv("XDG_RUNTIME_DIR");
	check(runtime_directory().empty());
}

void test_directory_made_private() {
	const std::string directory = root + "/made/run/wayland-canvas-remote";
	check(make_runtime_directory(directory));
	check(fsys::is_directory(directory) && mode_of(directory) == 0700);
	check(make_runtime_directory(directory), "again");
	// a directory that is there with other modes is restricted
	const std::string open = root + "/open";
	fsys::create_directories(open);
	chmod(open.c_str(), 0755);
	check(make_runtime_directory(open) && mode_of(open) == 0700);
	// a file in its place is no directory
	const std::string file = root + "/file";
	fs::write_text_atomic(file, "x");
	check(!make_runtime_directory(file));
}

void test_paths() {
	check(state_path("/run/x", "mac-mini") == "/run/x/mac-mini.json");
	check(lock_path("/run/x", "mac-mini") == "/run/x/mac-mini.lock");
	for (const char *id : {"", "../mac", "a/b", "Mac", "a.b"}) {
		check(state_path("/run/x", id).empty() && lock_path("/run/x", id).empty(), id);
	}
}

void test_text() {
	check(state_text(state_of(State::connecting))
		== R"({"state":"connecting","reason":"","pid":4242,"since":"2026-10-30T15:04:05Z"})");
	check(state_text(state_of(State::ended, "Disconnected", 7))
		== R"({"state":"ended","reason":"Disconnected","pid":7,"since":"2026-10-30T15:04:05Z"})");
	check(parse_state(state_text(state_of(State::connected))) == state_of(State::connected));
}

void test_parse_rejects() {
	const auto bad = [](std::string_view text) {
		check(!parse_state(text).has_value(), std::string(text));
	};
	bad("");
	bad("connecting");
	bad("[]");
	bad(R"({"state":"connecting","reason":"","pid":4242})");
	bad(R"({"state":"connecting","reason":"","since":"2026-10-30T15:04:05Z"})");
	bad(R"({"state":"connecting","pid":4242,"since":"2026-10-30T15:04:05Z"})");
	bad(R"({"reason":"","pid":4242,"since":"2026-10-30T15:04:05Z"})");
	bad(R"({"state":"waiting","reason":"","pid":4242,"since":"2026-10-30T15:04:05Z"})");
	bad(R"({"state":"connecting","reason":"","pid":"4242","since":"2026-10-30T15:04:05Z"})");
	bad(R"({"state":"connecting","reason":"","pid":4242,"since":"yesterday"})");
	bad(R"({"state":"connecting","reason":"","pid":4242,"since":"2026-10-30T15:04:05"})");
	bad(R"({"state":"connecting","reason":"","pid":4242,"since":"2026-10-30T15:04:05Zx"})");
	bad(R"({"state":"connecting","reason":"","pid":4242,"since":"2026-13-30T15:04:05Z"})");
	bad(R"({"state":"connecting","reason":"","pid":4242,"since":"2026-02-30T15:04:05Z"})");
	bad(R"({"state":"connecting","reason":"","pid":4242,"since":"2026-10-30T25:04:05Z"})");
}

// The file, written and read back; the pid is a live one.
void test_round_trip() {
	const std::string directory = root + "/round-trip";
	SessionState state = state_of(State::connecting, "", getpid());
	check(write_state(directory, "mac-mini", state));
	check(mode_of(directory) == 0700);
	check(read_state(directory, "mac-mini") == state);
	check(fs::read_text_file(directory + "/mac-mini.json").value_or("") == state_text(state) + "\n");

	state.state = State::connected;
	check(write_state(directory, "mac-mini", state));
	check(read_state(directory, "mac-mini") == state);

	// the end stays, with its sentence, and keeps it when read after the process is gone
	state = state_of(State::ended,
		"192.0.2.118 cannot be reached: \"Connection refused\" \xe2\x80\x94 \xc3\xa9", dead_pid());
	check(write_state(directory, "mac-mini", state));
	check(read_state(directory, "mac-mini") == state);

	check(write_state(directory, "studio", state_of(State::connecting, "", getpid())));
	check(names(directory) == std::set<std::string>{"mac-mini.json", "studio.json"});
	check(!read_state(directory, "studio-2").has_value(), "no such file");
}

void test_dead_pid_reads_as_ended() {
	check(pid_alive(getpid()));
	check(!pid_alive(dead_pid()));
	check(!pid_alive(0) && !pid_alive(-1));

	const SessionState connecting = state_of(State::connecting);
	check(as_read(connecting, true) == connecting);
	const SessionState stopped = as_read(connecting, false);
	check(stopped.state == State::ended && stopped.reason == "The session stopped");
	check(stopped.pid == connecting.pid && stopped.since == connecting.since);
	check(as_read(state_of(State::connected), false).reason == "The session stopped");
	check(as_read(state_of(State::connected), true) == state_of(State::connected));
	const SessionState ended = state_of(State::ended, "Disconnected");
	check(as_read(ended, false) == ended && as_read(ended, true) == ended);

	const std::string directory = root + "/dead";
	const pid_t gone = dead_pid();
	check(write_state(directory, "a", state_of(State::connecting, "", gone)));
	check(write_state(directory, "b", state_of(State::connected, "", gone)));
	check(write_state(directory, "c", state_of(State::ended, "Disconnected", gone)));
	check(write_state(directory, "d", state_of(State::connected, "", getpid())));
	for (const char *id : {"a", "b"}) {
		const std::optional<SessionState> read = read_state(directory, id);
		check(read.has_value() && read->state == State::ended
			&& read->reason == "The session stopped", id);
	}
	const std::optional<SessionState> kept = read_state(directory, "c");
	check(kept.has_value() && kept->reason == "Disconnected");
	const std::optional<SessionState> alive = read_state(directory, "d");
	check(alive.has_value() && alive->state == State::connected);
	// reading changes nothing on disk
	check(fs::read_text_file(directory + "/a.json").value_or("").contains("\"connecting\""));
}

void test_unreadable_state() {
	const std::string directory = root + "/unreadable";
	fsys::create_directories(directory);
	fs::write_text_atomic(directory + "/a.json", "not json");
	check(!read_state(directory, "a").has_value());
	fs::write_text_atomic(directory + "/b.json", std::string(70000, ' '));
	check(!read_state(directory, "b").has_value(), "too long");
	check(!read_state(directory, "../a").has_value());
	check(!read_state(directory, "").has_value());
}

// A write that fails leaves nothing behind, and a write that succeeds leaves only its file.
void test_no_partial_file() {
	const std::string directory = root + "/partial";
	check(write_state(directory, "a", state_of(State::connecting, "", getpid())));
	check(names(directory) == std::set<std::string>{"a.json"}, "only the state file");

	// the rename cannot replace a directory: the write fails and its temporary file goes
	fsys::create_directories(directory + "/b.json");
	check(!write_state(directory, "b", state_of(State::connecting, "", getpid())));
	check(names(directory) == std::set<std::string>{"a.json", "b.json"});
	check(fsys::is_directory(directory + "/b.json"));

	// no id leaves the directory
	check(!write_state(directory, "../escape", state_of(State::connecting)));
	check(!write_state(directory, "", state_of(State::connecting)));
	check(!fsys::exists(root + "/escape.json"));
	check(names(directory) == std::set<std::string>{"a.json", "b.json"});

	// a directory that cannot be made
	check(!write_state(root + "/file/under", "a", state_of(State::connecting)));
}

// Whoever reads while the session rewrites the file sees a whole state each time.
void test_readers_never_see_half_a_file() {
	const std::string directory = root + "/race";
	check(write_state(directory, "a", state_of(State::connecting, "", getpid())));
	std::atomic<bool> stop = false;
	std::atomic<int> reads = 0;
	std::atomic<int> torn = 0;
	std::thread reader([&] {
		while (!stop) {
			const std::optional<std::string> text = fs::read_text_file(directory + "/a.json");
			if (!text.has_value()) {
				torn++;
				continue;
			}
			const std::optional<SessionState> state = parse_state(*text);
			if (!state.has_value() || state->since != state_of(State::connecting).since) {
				torn++;
			}
			reads++;
		}
	});
	for (int i = 0; i < 400; i++) {
		SessionState state = state_of(i % 2 == 0 ? State::connected : State::ended,
			std::string(i % 3 == 0 ? 30000 : 12, 'x'), getpid());
		check(write_state(directory, "a", state));
	}
	// the reader has seen the file a while
	while (reads < 50) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	stop = true;
	reader.join();
	check(reads >= 50);
	check(torn == 0, std::format("{} torn reads in {}", torn.load(), reads.load()));
	check(names(directory) == std::set<std::string>{"a.json"});
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/remote-state-file";
	std::error_code ec;
	fsys::remove_all(root, ec);
	fsys::create_directories(root, ec);

	test_runtime_directory();
	test_directory_made_private();
	test_paths();
	test_text();
	test_parse_rejects();
	test_round_trip();
	test_dead_pid_reads_as_ended();
	test_unreadable_state();
	test_no_partial_file();
	test_readers_never_see_half_a_file();
	return unit::summary();
}
