#include "remote/input_hold.h"

namespace remote {

namespace {

// The bits of RemotePointer::buttons for the left, middle and right buttons.
constexpr std::uint8_t click_buttons = 0b111;

} // namespace

InputHold::InputHold(RemoteInput &mac, FrontOfMac &front, HoldClock &clock, unsigned timeout_ms)
	: mac_(mac), front_(front), clock_(clock), timeout_ms_(timeout_ms) {}

void InputHold::pointer(std::int64_t window, bool raises, const RemotePointer &pointer) {
	const bool press = raises && (pointer.buttons & ~buttons_ & click_buttons) != 0;
	buttons_ = pointer.buttons;
	take({.window = window, .needs_front = press, .event = pointer});
}

void InputHold::key(std::int64_t window, bool raises, RemoteKey key) {
	take({.window = window, .needs_front = raises && key.down, .event = key});
}

void InputHold::list_changed() {
	if (unraised_ && front_.in_front(*unraised_)) {
		unraised_.reset();
	}
	pump();
}

void InputHold::raised(std::int64_t window, bool worked) {
	if (!worked && waiting_ == window) {
		give_up();
	}
}

void InputHold::take(Item item) {
	// A hold for another window ends the first: nobody waits for its raise any more
	if (waiting_ && item.needs_front && item.window != *waiting_ && item.window != unraised_
		&& !front_.in_front(item.window)) {
		give_up();
	}
	queue_.push_back(std::move(item));
	pump();
}

bool InputHold::must_wait(const Item &head) const {
	return head.needs_front && head.window != unraised_ && !front_.in_front(head.window);
}

// Sends the queue's head while its window is where it must be, and asks for a raise when it is not.
void InputHold::pump() {
	while (!queue_.empty()) {
		const Item &head = queue_.front();
		if (must_wait(head)) {
			begin(head.window);
			return;
		}
		if (waiting_ == head.window) {
			end_wait();
		}
		const Item item = std::move(queue_.front());
		queue_.pop_front();
		send(item);
	}
}

void InputHold::begin(std::int64_t window) {
	if (waiting_ == window) {
		return;
	}
	unraised_.reset();
	waiting_ = window;
	clock_.after(timeout_ms_, [this] { give_up(); });
	front_.raise(window);
}

void InputHold::give_up() {
	if (!waiting_) {
		return;
	}
	unraised_ = waiting_;
	end_wait();
	pump();
}

void InputHold::end_wait() {
	waiting_.reset();
	clock_.cancel();
}

void InputHold::send(const Item &item) {
	if (const auto *pointer = std::get_if<RemotePointer>(&item.event)) {
		mac_.pointer(*pointer);
		return;
	}
	mac_.key(std::get<RemoteKey>(item.event));
}

} // namespace remote
