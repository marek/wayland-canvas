// Unit tests for src/remote/input_hold.cpp: input for a window that is not in front on the Mac
// waits for one raise, in order, and goes when the window list shows the window in front; when the
// raise fails, the timeout runs out or another window's hold begins, what it needs the window in
// front for is dropped. Time is a clock the test moves. Run via `meson test` (test
// 'remote-input-hold').

#include <cstdint>
#include <format>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "remote/input_hold.h"

namespace {

using unit::check;
using namespace remote;
using Log = std::vector<std::string>;

constexpr std::uint8_t left = 1;
constexpr std::uint8_t wheel_up = 1 << 3;
constexpr unsigned timeout = 400;

// One log of what reaches the Mac and what is asked of it, so the order across both is checked.
class Rig : public RemoteInput, public FrontOfMac, public HoldClock {
public:
	Rig() : hold(*this, *this, *this, timeout) {}

	void pointer(const RemotePointer &pointer) override {
		log.push_back(std::format("pointer {},{} b{}", pointer.x, pointer.y, pointer.buttons));
	}
	void key(RemoteKey key) override {
		log.push_back(std::format("key {} {}", key.keysym, key.down ? "down" : "up"));
	}
	bool in_front(std::int64_t window) const override { return front.contains(window); }
	void raise(std::int64_t window) override { log.push_back(std::format("raise {}", window)); }
	void after(unsigned ms, std::function<void()> function) override {
		due = now + ms;
		pending = std::move(function);
	}
	void cancel() override { pending = nullptr; }

	// The window list shows `window` frontmost.
	void bring_to_front(std::int64_t window) {
		front = {window};
		hold.list_changed();
	}
	void advance(unsigned ms) {
		now += ms;
		if (pending && now >= due) {
			const std::function<void()> function = std::move(pending);
			pending = nullptr;
			function();
		}
	}
	bool timer_armed() const { return static_cast<bool>(pending); }

	InputHold hold;
	Log log;
	std::set<std::int64_t> front;

private:
	unsigned now = 0;
	unsigned due = 0;
	std::function<void()> pending;
};

RemotePointer at(int x, int y, std::uint8_t buttons = 0) {
	return {x, y, buttons};
}

void input_for_the_window_in_front_passes_at_once() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(1, true, at(5, 6));
	rig.hold.pointer(1, true, at(5, 6, left));
	rig.hold.key(1, true, {65, true});
	check((rig.log == Log{"pointer 5,6 b0", "pointer 5,6 b1", "key 65 down"}), "everything went, nothing asked");
	check(!rig.timer_armed(), "no timeout is running");
}

void motion_and_releases_need_no_raise() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(1, true, at(1, 1, left));
	rig.hold.pointer(2, true, at(1, 1));
	rig.hold.pointer(2, true, at(2, 2));
	rig.hold.key(2, true, {65, false});
	check((rig.log == Log{"pointer 1,1 b1", "pointer 1,1 b0", "pointer 2,2 b0", "key 65 up"}),
		"a release, a motion and a key going up pass for a window behind");
}

void the_wheel_over_a_window_behind_raises_it_first() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(1, 1));
	rig.hold.pointer(2, true, at(1, 1, wheel_up));
	rig.hold.pointer(2, true, at(1, 1));
	check((rig.log == Log{"pointer 1,1 b0", "raise 2"}), "the wheel asked for the raise and waits, with what follows");
	rig.bring_to_front(2);
	check((rig.log == Log{"pointer 1,1 b0", "raise 2", "pointer 1,1 b8", "pointer 1,1 b0"}),
		"the step went once the window was in front");
	rig.hold.pointer(2, true, at(1, 1, wheel_up));
	rig.hold.pointer(2, true, at(1, 1));
	check(rig.log.size() == 6, "a step on the window in front goes at once");
}

void a_wheel_step_whose_raise_failed_is_dropped_with_its_release() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(1, 1, wheel_up));
	rig.hold.pointer(2, true, at(1, 1));
	rig.hold.pointer(2, true, at(1, 1, wheel_up));
	rig.hold.pointer(2, true, at(1, 1));
	rig.hold.raised(2, false);
	check((rig.log == Log{"raise 2"}), "no step reached the Mac, down or up");
}

void a_window_that_does_not_raise_passes() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(9, false, at(3, 3, left));
	rig.hold.key(9, false, {65, true});
	check((rig.log == Log{"pointer 3,3 b1", "key 65 down"}), "a popup or the menu bar is never raised");
}

void a_press_waits_for_the_window_and_goes_when_it_is_in_front() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(10, 10));
	rig.hold.pointer(2, true, at(10, 10, left));
	check((rig.log == Log{"pointer 10,10 b0", "raise 2"}), "the motion went and the press asked for the raise");
	rig.hold.pointer(2, true, at(10, 10));
	rig.hold.pointer(2, true, at(11, 12));
	check(rig.log.size() == 2, "the release and the next motion wait behind the press");
	rig.hold.list_changed();
	check(rig.log.size() == 2, "a list that does not show the window in front releases nothing");
	rig.bring_to_front(2);
	check((rig.log == Log{"pointer 10,10 b0", "raise 2", "pointer 10,10 b1", "pointer 10,10 b0", "pointer 11,12 b0"}),
		"the queue went in order once the window was in front");
	check(!rig.timer_armed(), "the timeout was stopped");
}

// The windows go while a raise is waited for: the key-up they let go of is queued behind it, and
// a flush sends it, as the Mac holds the key, but drops the press that waited for the raise and
// the release of that press, with no raise left to wait for.
void a_flush_lets_go_of_what_the_mac_holds_and_drops_what_waited() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(1, true, {65, true});
	rig.hold.pointer(2, true, at(4, 4, left));
	rig.hold.key(1, true, {65, false});
	rig.hold.pointer(2, true, at(4, 4));
	check((rig.log == Log{"key 65 down", "raise 2"}), "the press waits for its window's raise, with what comes after");
	check(rig.timer_armed(), "and the timeout runs");
	rig.hold.flush();
	check((rig.log == Log{"key 65 down", "raise 2", "key 65 up"}),
		"the flush let go of the key the Mac holds and dropped the press and its release");
	check(!rig.timer_armed(), "and the timeout was stopped");
	rig.hold.key(2, true, {66, true});
	check(rig.log.back() == "raise 2", "a hold begins afresh after it");
}

void the_raise_is_asked_once() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.hold.key(2, true, {65, false});
	rig.hold.key(2, true, {66, true});
	rig.hold.pointer(2, true, at(1, 1, left));
	rig.hold.list_changed();
	rig.hold.list_changed();
	int raises = 0;
	for (const std::string &line : rig.log) {
		raises += line.starts_with("raise") ? 1 : 0;
	}
	check(raises == 1, "one raise for everything held");
	check(rig.log.size() == 1, "and nothing went");
}

void keys_for_a_window_are_held_in_order_and_modifiers_too() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(3, true, {0xffe9, true});
	rig.hold.key(3, true, {99, true});
	rig.hold.key(3, true, {99, false});
	rig.hold.key(3, true, {0xffe9, false});
	rig.bring_to_front(3);
	check((rig.log == Log{"raise 3", "key 65513 down", "key 99 down", "key 99 up", "key 65513 up"}),
		"the keys went in the order they were typed");
}

void the_timeout_drops_what_waited_for_the_window() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(4, 4, left));
	rig.hold.pointer(2, true, at(4, 4));
	rig.hold.key(2, true, {65, true});
	rig.hold.key(2, true, {65, false});
	rig.advance(timeout - 1);
	check(rig.log.size() == 1, "held until the timeout");
	rig.advance(1);
	check((rig.log == Log{"raise 2"}), "the press, the key and their releases are dropped at the timeout");
	check(!rig.timer_armed(), "the timeout is spent");
}

void the_input_of_other_windows_behind_a_dropped_hold_goes() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.hold.pointer(1, true, at(9, 9));
	rig.hold.key(1, true, {66, true});
	rig.hold.key(1, true, {66, false});
	rig.advance(timeout);
	check((rig.log == Log{"raise 2", "pointer 9,9 b0", "key 66 down", "key 66 up"}),
		"the key for the window behind was dropped, what the window in front typed went in order");
}

void a_drag_whose_press_was_dropped_moves_without_the_button() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(4, 4, left));
	rig.hold.pointer(2, true, at(5, 5, left));
	rig.hold.raised(2, false);
	rig.hold.pointer(2, true, at(6, 6, left));
	rig.hold.pointer(2, true, at(6, 6));
	rig.hold.pointer(2, true, at(7, 7));
	check((rig.log == Log{"raise 2", "pointer 5,5 b0", "pointer 6,6 b0", "pointer 7,7 b0"}),
		"the moves went with no button held and the release said nothing");
}

void a_key_up_whose_down_was_dropped_is_dropped_and_another_goes() {
	Rig rig;
	rig.front = {2};
	rig.hold.key(2, true, {70, true});
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.hold.key(2, true, {70, false});
	rig.hold.raised(2, false);
	rig.hold.key(2, true, {65, false});
	check((rig.log == Log{"key 70 down", "raise 2", "key 70 up"}),
		"the up of a key the Mac holds went, the up of the dropped one did not");
}

void a_window_whose_raise_did_not_show_asks_again_at_its_next_press() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.advance(timeout);
	rig.hold.key(2, true, {66, true});
	check((rig.log == Log{"raise 2", "raise 2"}), "the next key asked for a raise of its own and waits");
	rig.bring_to_front(2);
	check((rig.log == Log{"raise 2", "raise 2", "key 66 down"}), "and went once the window was in front");
}

void a_raise_that_failed_drops_at_once() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.hold.raised(2, true);
	check(rig.log.size() == 1, "a raise that worked drops nothing: the list says when");
	rig.hold.raised(5, false);
	check(rig.log.size() == 1, "the answer for another window changes nothing");
	rig.hold.raised(2, false);
	check((rig.log == Log{"raise 2"}), "a failed raise dropped the key");
	check(!rig.timer_armed(), "the timeout is stopped");
}

void a_second_windows_hold_drops_the_first_ones_queue() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(10, 10, left));
	rig.hold.pointer(2, true, at(10, 10));
	check((rig.log == Log{"raise 2"}), "the first window's hold is waiting");
	rig.hold.pointer(3, true, at(50, 50, left));
	check((rig.log == Log{"raise 2", "raise 3"}),
		"the first queue was dropped, press and release, and the second window asked for its raise");
	rig.hold.pointer(3, true, at(50, 50));
	rig.bring_to_front(3);
	check((rig.log == Log{"raise 2", "raise 3", "pointer 50,50 b1", "pointer 50,50 b0"}),
		"the second window's input went once it was in front");
	check(!rig.timer_armed(), "no timeout is left running");
}

void input_of_a_window_in_front_queues_behind_a_hold() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.hold.pointer(1, true, at(9, 9));
	rig.hold.key(1, true, {66, true});
	check((rig.log == Log{"raise 2"}), "the window in front's input does not pass the held key");
	rig.bring_to_front(2);
	check((rig.log == Log{"raise 2", "key 65 down", "pointer 9,9 b0", "raise 1"}),
		"it followed in order, and the key waits for its own window now that another is in front");
}

void a_press_for_another_window_after_one_in_front_starts_its_own_hold() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(1, true, at(2, 2, left));
	rig.hold.pointer(1, true, at(2, 2));
	rig.hold.pointer(2, true, at(7, 7, left));
	check((rig.log == Log{"pointer 2,2 b1", "pointer 2,2 b0", "raise 2"}),
		"the window in front's click went, the other asked");
}

void the_held_input_of_a_window_goes_through_the_hold() {
	Rig rig;
	rig.front = {1};
	HeldInput input(rig.hold, 2, true);
	input.key({65, true});
	input.pointer(at(1, 2));
	check((rig.log == Log{"raise 2"}), "held with the window's own id");
	rig.bring_to_front(2);
	check((rig.log == Log{"raise 2", "key 65 down", "pointer 1,2 b0"}), "and released");
	HeldInput popup(rig.hold, 9, false);
	popup.pointer(at(3, 4, left));
	check(rig.log.back() == "pointer 3,4 b1", "a window that does not raise passes");
}

} // namespace

int main() {
	input_for_the_window_in_front_passes_at_once();
	motion_and_releases_need_no_raise();
	the_wheel_over_a_window_behind_raises_it_first();
	a_wheel_step_whose_raise_failed_is_dropped_with_its_release();
	a_window_that_does_not_raise_passes();
	a_press_waits_for_the_window_and_goes_when_it_is_in_front();
	the_raise_is_asked_once();
	keys_for_a_window_are_held_in_order_and_modifiers_too();
	the_timeout_drops_what_waited_for_the_window();
	the_input_of_other_windows_behind_a_dropped_hold_goes();
	a_drag_whose_press_was_dropped_moves_without_the_button();
	a_key_up_whose_down_was_dropped_is_dropped_and_another_goes();
	a_window_whose_raise_did_not_show_asks_again_at_its_next_press();
	a_raise_that_failed_drops_at_once();
	a_second_windows_hold_drops_the_first_ones_queue();
	a_flush_lets_go_of_what_the_mac_holds_and_drops_what_waited();
	input_of_a_window_in_front_queues_behind_a_hold();
	a_press_for_another_window_after_one_in_front_starts_its_own_hold();
	the_held_input_of_a_window_goes_through_the_hold();
	return unit::summary();
}
