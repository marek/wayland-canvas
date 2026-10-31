// Unit tests for src/remote/input_hold.cpp: input for a window that is not in front on the Mac
// for one raise, in order, and goes when the window list shows the window in front or the timeout
// runs out. Time is a clock the test moves. Run via `meson test` (test 'remote-input-hold').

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
	rig.hold.pointer(2, true, at(1, 1));
	rig.hold.pointer(2, true, at(1, 1, wheel_up));
	rig.hold.pointer(2, true, at(1, 1));
	rig.hold.key(2, true, {65, false});
	check((rig.log == Log{"pointer 1,1 b0", "pointer 1,1 b8", "pointer 1,1 b0", "key 65 up"}),
		"motion, the wheel and a key going up pass for a window behind");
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

void the_timeout_releases_the_queue_in_order() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(4, 4, left));
	rig.hold.pointer(2, true, at(4, 4));
	rig.advance(timeout - 1);
	check(rig.log.size() == 1, "held until the timeout");
	rig.advance(1);
	check((rig.log == Log{"raise 2", "pointer 4,4 b1", "pointer 4,4 b0"}), "released in order at the timeout");
	check(!rig.timer_armed(), "the timeout is spent");
}

void a_window_whose_raise_did_not_show_is_not_waited_for_again() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.advance(timeout);
	rig.hold.key(2, true, {66, true});
	rig.hold.pointer(2, true, at(1, 1, left));
	check((rig.log == Log{"raise 2", "key 65 down", "key 66 down", "pointer 1,1 b1"}),
		"the later input went at once and asked for no second raise");
	rig.bring_to_front(2);
	rig.front = {1};
	rig.hold.list_changed();
	rig.hold.key(2, true, {67, true});
	check((rig.log == Log{"raise 2", "key 65 down", "key 66 down", "pointer 1,1 b1", "raise 2"}),
		"after the window was in front and left it, input waits for a raise again");
}

void a_raise_that_failed_releases_at_once() {
	Rig rig;
	rig.front = {1};
	rig.hold.key(2, true, {65, true});
	rig.hold.raised(2, true);
	check(rig.log.size() == 1, "a raise that worked releases nothing: the list says when");
	rig.hold.raised(5, false);
	check(rig.log.size() == 1, "the answer for another window changes nothing");
	rig.hold.raised(2, false);
	check((rig.log == Log{"raise 2", "key 65 down"}), "a failed raise released the key");
	check(!rig.timer_armed(), "the timeout is stopped");
}

void a_second_windows_hold_sends_the_first_ones_queue() {
	Rig rig;
	rig.front = {1};
	rig.hold.pointer(2, true, at(10, 10, left));
	rig.hold.pointer(2, true, at(10, 10));
	check((rig.log == Log{"raise 2"}), "the first window's hold is waiting");
	rig.hold.pointer(3, true, at(50, 50, left));
	check((rig.log == Log{"raise 2", "pointer 10,10 b1", "pointer 10,10 b0", "raise 3"}),
		"the first queue went, in order, and the second window asked for its raise");
	rig.hold.pointer(3, true, at(50, 50));
	rig.bring_to_front(3);
	check((rig.log == Log{"raise 2", "pointer 10,10 b1", "pointer 10,10 b0", "raise 3", "pointer 50,50 b1", "pointer 50,50 b0"}),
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
	a_window_that_does_not_raise_passes();
	a_press_waits_for_the_window_and_goes_when_it_is_in_front();
	the_raise_is_asked_once();
	keys_for_a_window_are_held_in_order_and_modifiers_too();
	the_timeout_releases_the_queue_in_order();
	a_window_whose_raise_did_not_show_is_not_waited_for_again();
	a_raise_that_failed_releases_at_once();
	a_second_windows_hold_sends_the_first_ones_queue();
	input_of_a_window_in_front_queues_behind_a_hold();
	a_press_for_another_window_after_one_in_front_starts_its_own_hold();
	the_held_input_of_a_window_goes_through_the_hold();
	return unit::summary();
}
