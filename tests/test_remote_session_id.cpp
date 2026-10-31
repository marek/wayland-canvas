// Unit tests for src/remote/session_id.cpp: where an account's session id of
// xdg-session-management-v1 is kept, and what is read back of it. Files live under
// $CANVAS_TMP/unit/remote-session-id. Run via `meson test` (test 'remote-session-id').

#include <cstdlib>
#include <filesystem>
#include <string>

#include "check.h"
#include "core/fs.h"
#include "remote/session_id.h"

namespace {

using unit::check;
using namespace remote;
namespace fsys = std::filesystem;

std::string root;

void test_path() {
	setenv("XDG_STATE_HOME", "/state", 1);
	check(session_id_path("mac-mini") == "/state/wayland-canvas-remote/mac-mini.session");
	for (const char *id : {"", "../mac", "a/b", "Mac", "a.b"}) {
		check(session_id_path(id).empty(), id);
	}
	// the accounts file's rule: a relative or empty state home is HOME's
	setenv("XDG_STATE_HOME", "state", 1);
	setenv("HOME", "/home/marek", 1);
	check(session_id_path("mac") == "/home/marek/.local/state/wayland-canvas-remote/mac.session");
	unsetenv("XDG_STATE_HOME");
	check(session_id_path("mac") == "/home/marek/.local/state/wayland-canvas-remote/mac.session");
	unsetenv("HOME");
	check(session_id_path("mac").empty(), "no state directory is known");
	setenv("XDG_STATE_HOME", root.c_str(), 1);
}

void test_round_trip() {
	check(read_session_id("mac").empty(), "no file, no id");
	check(write_session_id("mac", "0123456789abcdef0123456789abcdef"));
	check(read_session_id("mac") == "0123456789abcdef0123456789abcdef");
	check(read_session_id("other").empty(), "another account has its own");
	check(write_session_id("mac", "fedcba9876543210fedcba9876543210"));
	check(read_session_id("mac") == "fedcba9876543210fedcba9876543210", "the new id replaces it");
	const std::string text = fs::read_text_file(session_id_path("mac")).value_or("");
	check(text == "fedcba9876543210fedcba9876543210\n", "one line");
}

void test_refuses_what_is_no_id() {
	check(!write_session_id("mac", ""), "an empty id");
	check(!write_session_id("mac", "two\nlines"), "a control character");
	check(!write_session_id("mac", std::string(256, 'a')), "too long");
	check(!write_session_id("../mac", "abc"), "an account id that is no id");
	check(write_session_id("mac", std::string(255, 'a')), "the longest");
}

void test_unusable_file_reads_as_none() {
	const std::string path = session_id_path("mac");
	for (const char *text : {"", "\n", "a\nb\n", "a\tb\n"}) {
		fs::write_text_atomic(path, text);
		check(read_session_id("mac").empty(), text);
	}
	fs::write_text_atomic(path, std::string(256, 'a') + "\n");
	check(read_session_id("mac").empty(), "too long");
	fs::write_text_atomic(path, "abc");
	check(read_session_id("mac") == "abc", "no final newline");
}

} // namespace

int main() {
	const char *env = std::getenv("CANVAS_TMP");
	root = env != nullptr && *env != '\0' ? env : "tmp";
	root += "/unit/remote-session-id";
	std::error_code ec;
	fsys::remove_all(root, ec);
	fsys::create_directories(root, ec);
	root = fsys::absolute(root).string();
	setenv("XDG_STATE_HOME", root.c_str(), 1);

	test_path();
	test_round_trip();
	test_refuses_what_is_no_id();
	test_unusable_file_reads_as_none();
	return unit::summary();
}
