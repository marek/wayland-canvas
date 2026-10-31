// Unit tests for src/remote/off_screen_windows.cpp: a window the Mac has off its screen is
// minimized here and shown again when it is back, and one the user restores here is brought back
// on the Mac. Time is a clock the test moves. Run via `meson test` (test 'remote-off-screen').

#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "remote/off_screen_windows.h"

namespace {

using unit::check;
using namespace remote;
using Log = std::vector<std::string>;

constexpr unsigned timeout = 400;

// One log of what is asked here and of the Mac, in order.
class Rig : public OffScreenEvents, public HoldClock {
public:
	Rig() : windows(*this, *this, timeout) {}

	void minimize(std::int64_t window) override { log.push_back(std::format("minimize {}", window)); }
	void show_again(std::int64_t window) override { log.push_back(std::format("show {}", window)); }
	void restore_on_mac(std::int64_t window) override { log.push_back(std::format("restore {}", window)); }
	void after(unsigned ms, std::function<void()> function) override {
		due = now + ms;
		pending = std::move(function);
	}
	void cancel() override { pending = nullptr; }

	void list(std::vector<WindowStanding> standing) { windows.list(standing); }
	void advance(unsigned ms) {
		now += ms;
		if (pending && now >= due) {
			const std::function<void()> function = std::move(pending);
			pending = nullptr;
			function();
		}
	}

	OffScreenWindows windows;
	Log log;

private:
	unsigned now = 0;
	unsigned due = 0;
	std::function<void()> pending;
};

void a_window_that_leaves_the_screen_is_minimized_once() {
	Rig rig;
	rig.list({{1, false}, {2, false}});
	check(rig.log.empty(), "windows on the screen are left as they are");
	rig.list({{1, false}, {2, true}});
	check((rig.log == Log{"minimize 2"}), "the one that leaves is minimized");
	rig.list({{1, false}, {2, true}});
	rig.list({{2, true}, {1, false}});
	check((rig.log == Log{"minimize 2"}), "and once, however often the list says so");
}

void a_window_that_comes_back_by_itself_is_shown_again() {
	Rig rig;
	rig.list({{1, false}});
	rig.list({{1, true}});
	rig.windows.configured(1, false);
	rig.list({{1, false}});
	check((rig.log == Log{"minimize 1", "show 1"}), "it is minimized, then shown again");
	rig.list({{1, false}});
	check(rig.log.size() == 2, "once");
	rig.list({{1, true}});
	rig.list({{1, false}});
	check((rig.log == Log{"minimize 1", "show 1", "minimize 1", "show 1"}), "each time it goes and returns");
}

void a_window_that_is_not_listed_is_forgotten() {
	Rig rig;
	rig.list({{1, true}});
	rig.list({});
	rig.list({{1, true}});
	check((rig.log == Log{"minimize 1", "minimize 1"}), "a window the Mac closed and opened again starts afresh");
}

void a_window_restored_here_is_brought_back_on_the_mac() {
	Rig rig;
	rig.list({{1, false}});
	rig.windows.configured(1, true);
	rig.list({{1, true}});
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	check((rig.log == Log{"minimize 1", "restore 1"}), "the compositor activating it asks the Mac to bring it back");
	rig.windows.configured(1, true);
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	check(rig.log.size() == 2, "and only once while the Mac does it");
	rig.windows.raise_answered(1, true);
	rig.list({{1, false}});
	rig.advance(2 * timeout);
	check(rig.log.size() == 2, "the window stays shown when the list shows it back, and is not shown again");
	rig.list({{1, false}});
	check(rig.log.size() == 2, "nor is it later");
}

void a_window_that_was_active_when_minimized_is_not_a_restore() {
	Rig rig;
	rig.list({{1, false}});
	rig.windows.configured(1, true);
	rig.list({{1, true}});
	rig.windows.configured(1, true);
	check((rig.log == Log{"minimize 1"}), "a configure of the activation that was in effect restores nothing");
}

void a_window_that_is_not_minimized_by_the_mac_is_left_alone() {
	Rig rig;
	rig.list({{1, false}});
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	rig.windows.configured(1, false);
	check(rig.log.empty(), "activating a window the Mac has on its screen asks nothing");
	rig.windows.configured(9, true);
	check(rig.log.empty(), "nor does a window that was never listed");
}

void a_refused_restore_minimizes_the_window_again() {
	Rig rig;
	rig.list({{1, true}});
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	rig.windows.raise_answered(1, false);
	check((rig.log == Log{"minimize 1", "restore 1", "minimize 1"}), "the Mac refusing leaves the window minimized");
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	check((rig.log == Log{"minimize 1", "restore 1", "minimize 1", "restore 1"}), "and the user may try again");
}

void a_restore_the_list_does_not_show_is_minimized_again() {
	Rig rig;
	rig.list({{1, true}});
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	rig.windows.raise_answered(1, true);
	rig.list({{1, true}});
	rig.advance(timeout - 1);
	check((rig.log == Log{"minimize 1", "restore 1"}), "the list may take a while to show it back");
	rig.advance(1);
	check((rig.log == Log{"minimize 1", "restore 1", "minimize 1"}), "and when it does not in time the window is minimized again");
	rig.windows.configured(1, false);
	rig.list({{1, false}});
	check(rig.log.back() == "show 1", "one that comes back later is shown again");
}

void a_restore_that_shows_in_time_is_not_undone() {
	Rig rig;
	rig.list({{1, true}});
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	rig.windows.raise_answered(1, true);
	rig.advance(timeout / 2);
	rig.list({{1, false}});
	rig.advance(timeout);
	check((rig.log == Log{"minimize 1", "restore 1"}), "the window shown back before the timeout stays");
}

void a_refusal_for_a_window_that_is_not_restoring_changes_nothing() {
	Rig rig;
	rig.list({{1, false}});
	rig.windows.raise_answered(1, false);
	rig.windows.raise_answered(7, true);
	check(rig.log.empty(), "an answer for a raise that was not a restore is not this class's");
}

void a_window_that_leaves_again_after_a_restore_is_minimized_again() {
	Rig rig;
	rig.list({{1, true}});
	rig.windows.configured(1, false);
	rig.windows.configured(1, true);
	rig.windows.raise_answered(1, true);
	rig.list({{1, false}});
	rig.list({{1, true}});
	check((rig.log == Log{"minimize 1", "restore 1", "minimize 1"}), "it is a window that left again, and is minimized");
}

} // namespace

int main() {
	a_window_that_leaves_the_screen_is_minimized_once();
	a_window_that_comes_back_by_itself_is_shown_again();
	a_window_that_is_not_listed_is_forgotten();
	a_window_restored_here_is_brought_back_on_the_mac();
	a_window_that_was_active_when_minimized_is_not_a_restore();
	a_window_that_is_not_minimized_by_the_mac_is_left_alone();
	a_refused_restore_minimizes_the_window_again();
	a_restore_the_list_does_not_show_is_minimized_again();
	a_restore_that_shows_in_time_is_not_undone();
	a_refusal_for_a_window_that_is_not_restoring_changes_nothing();
	a_window_that_leaves_again_after_a_restore_is_minimized_again();
	return unit::summary();
}
