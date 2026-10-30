// End-to-end scenario for the state a session ends with when the machine shuts
// down or restarts (docs/intents/workspace/restore-at-login.md): a stand-in
// logind owns org.freedesktop.login1 on a private system bus (see
// harness/bus.h; the machine's logind is never reached), and the compositor,
// which owns scratch session files, watches it. The compositor holds a delay
// lock for the shutdown from the start. With one window open the stand-in
// emits PrepareForShutdown(true): session.json lists the window, and was on
// disk when the compositor closed the lock's descriptor. A window opened
// after that is not in the file, which stays as the shutdown left it. With
// the shutdown called off (PrepareForShutdown(false)) the compositor takes
// the lock again and the state is kept current again, the window opened
// meanwhile included.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core/config.h"
#include "core/fs.h"
#include "core/process.h"
#include "core/server.h"
#include "harness/bus.h"
#include "harness/check.h"
#include "harness/child.h"
#include "harness/devices.h"
#include "harness/files.h"
#include "harness/layout.h"
#include "harness/run.h"
#include "restore/saved_session.h"

using namespace harness;

namespace {

constexpr const char *first_title = "before-shutdown";
constexpr const char *late_title = "after-shutdown";
constexpr long long not_released = -2;

Child logind; // the stand-in
std::string state_at_release; // session.json as the shutdown left it

std::string session_file() {
	return std::format("{}/{}/{}", std::getenv("XDG_STATE_HOME"), config::session_state_dir,
		config::session_file);
}

void open_window(const char *title) {
	spawn(std::format("foot -T {} sh -c 'exec sleep 600'", title).c_str());
}

// How many shutdown delays the stand-in has handed out.
int delays_granted() {
	return logind.count("SHUTDOWN granted");
}

// The size the stand-in found session.json at when the compositor closed the
// delay's descriptor, -1 for none; not_released while it was not closed.
long long size_at_release() {
	constexpr std::string_view marker = "SHUTDOWN released ";
	std::string_view said = logind.said();
	std::size_t at = said.find(marker);
	if (at == std::string_view::npos) {
		return not_released;
	}
	return std::strtoll(std::string(said.substr(at + marker.size())).c_str(), nullptr, 10);
}

std::optional<restore::SavedSession> saved_state() {
	std::optional<std::string> text = fs::read_text_file(session_file());
	if (!text.has_value()) {
		return std::nullopt;
	}
	std::expected<restore::SavedSession, std::string> state = restore::from_json(*text);
	if (!state.has_value()) {
		return std::nullopt;
	}
	return std::move(*state);
}

std::size_t windows_saved() {
	std::optional<restore::SavedSession> state = saved_state();
	return state.has_value() ? state->windows.size() : 0;
}

bool lists(const restore::SavedSession &state, std::string_view title) {
	for (const restore::SavedWindow &window : state.windows) {
		if (window.title == title) {
			return true;
		}
	}
	return false;
}

Result devices_and_a_window() {
	attach_pointer();
	attach_keyboard();
	open_window(first_title);
	return after(600);
}

Result the_delay_is_held() {
	if (auto wait = wait_for(titled(first_title) != nullptr && delays_granted() >= 1)) {
		return *wait;
	}
	check(delays_granted() == 1, std::format(
		"the compositor asked logind for one shutdown delay ({})", delays_granted()));
	check(size_at_release() == not_released, "and holds it");
	// The file the shutdown writes is its own, not one the keep timer made.
	std::filesystem::remove(session_file());
	logind.signal(SIGRTMIN);
	return after(300);
}

Result the_state_is_written_before_the_delay_is_let_go() {
	if (auto wait = wait_for(size_at_release() != not_released)) {
		return *wait;
	}
	check(size_at_release() > 0, std::format(
		"session.json was on disk when the delay was let go ({} bytes)", size_at_release()));
	std::optional<restore::SavedSession> state = saved_state();
	check(state.has_value(), "session.json reads back");
	if (state.has_value()) {
		check(state->windows.size() == 1 && lists(*state, first_title),
			std::format("it lists the one window that was open ({} listed)",
				state->windows.size()));
		check(!state->reopen.has_value(), "and carries no switch for the next login");
	}
	state_at_release = read_text(session_file());
	open_window(late_title);
	return after(600);
}

Result a_window_opened_after_it() {
	if (auto wait = wait_for(titled(late_title) != nullptr)) {
		return *wait;
	}
	// Past the time a write of the change would wait.
	return after(config::session_keep_interval_ms + 1500);
}

Result the_state_stays_as_the_shutdown_left_it() {
	check(read_text(session_file()) == state_at_release,
		"a window opened after the shutdown began is not saved: the state is frozen");
	logind.signal(SIGRTMIN + 1);
	return after(300);
}

Result the_shutdown_is_called_off() {
	if (auto wait = wait_for(logind.said_line("SHUTDOWN cancel") && delays_granted() >= 2)) {
		return *wait;
	}
	check(delays_granted() == 2, "the compositor took the shutdown delay again");
	return after(0);
}

Result the_state_is_kept_again() {
	Wait kept_in{250, config::session_keep_interval_ms + 10'000};
	if (auto wait = wait_for(windows_saved() == 2, kept_in)) {
		return *wait;
	}
	std::optional<restore::SavedSession> state = saved_state();
	check(state.has_value() && lists(*state, first_title) && lists(*state, late_title),
		"the state is kept current again: it lists the window opened meanwhile too");
	return finish();
}

} // namespace

int main() {
	if (!begin("shutdown", {"WAYLAND_CANVAS_BIN", "CANVAS_LOGIND_STANDIN"})) {
		return 2;
	}
	// Not the lid's folder: scenarios run side by side.
	if (!start_private_buses(tmp_root() + "/sb-shutdown")) {
		return 2;
	}
	// Before the compositor starts: it asks logind for its session and its
	// delays at start.
	if (!logind.start_client("CANVAS_LOGIND_STANDIN", {"--file-at-release", session_file()})
			|| !logind.prints("READY", 5000)) {
		std::fprintf(stderr, "shutdown: the logind stand-in did not start: %s\n",
			logind.since(0).c_str());
		stop_private_buses();
		return 2;
	}
	Options options;
	options.start_bar = false; // the suites never spawn the shell
	options.watch_logind = true;
	options.own_session_files = true;
	int status = run(options, {
		{"devices and a window", devices_and_a_window},
		{"the delay is held", the_delay_is_held},
		{"the state is written before the delay is let go",
			the_state_is_written_before_the_delay_is_let_go},
		{"a window opened after it", a_window_opened_after_it},
		{"the state stays as the shutdown left it", the_state_stays_as_the_shutdown_left_it},
		{"the shutdown is called off", the_shutdown_is_called_off},
		{"the state is kept again", the_state_is_kept_again},
	});
	stop_private_buses();
	return status;
}
