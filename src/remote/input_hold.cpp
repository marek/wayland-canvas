#include "remote/input_hold.h"

namespace remote {

InputHold::InputHold(RemoteInput &mac, FrontOfMac &front, HoldClock &clock, unsigned timeout_ms)
	: mac_(mac), front_(front), clock_(clock), timeout_ms_(timeout_ms) {}

void InputHold::pointer(std::int64_t window, bool raises, const RemotePointer &pointer) {
	const auto pressed = static_cast<std::uint8_t>(pointer.buttons & ~buttons_);
	const auto released = static_cast<std::uint8_t>(buttons_ & ~pointer.buttons);
	buttons_ = pointer.buttons;
	take({.window = window, .needs_front = raises && pressed != 0, .pressed = pressed, .released = released,
		.event = pointer});
}

void InputHold::key(std::int64_t window, bool raises, RemoteKey key) {
	take({.window = window, .needs_front = raises && key.down, .event = key});
}

void InputHold::list_changed() {
	pump();
}

void InputHold::raised(std::int64_t window, bool worked) {
	if (!worked && waiting_ == window) {
		give_up();
	}
}

void InputHold::flush() {
	end_wait();
	while (!queue_.empty()) {
		const Item item = std::move(queue_.front());
		queue_.pop_front();
		if (item.dropped || must_wait(item)) {
			remember_dropped(item);
		} else {
			send(item);
		}
	}
}

void InputHold::take(Item item) {
	// A hold for another window ends the first: nobody waits for its raise any more
	if (waiting_ && item.needs_front && item.window != *waiting_ && !front_.in_front(item.window)) {
		give_up();
	}
	queue_.push_back(std::move(item));
	pump();
}

bool InputHold::must_wait(const Item &head) const {
	return head.needs_front && !front_.in_front(head.window);
}

// Sends the queue's head while its window is where it must be, and asks for a raise when it is not.
void InputHold::pump() {
	while (!queue_.empty()) {
		const Item &head = queue_.front();
		if (!head.dropped && must_wait(head)) {
			begin(head.window);
			return;
		}
		if (!head.dropped && waiting_ == head.window) {
			end_wait();
		}
		const Item item = std::move(queue_.front());
		queue_.pop_front();
		if (item.dropped) {
			remember_dropped(item);
		} else {
			send(item);
		}
	}
}

void InputHold::begin(std::int64_t window) {
	if (waiting_ == window) {
		return;
	}
	waiting_ = window;
	clock_.after(timeout_ms_, [this] { give_up(); });
	front_.raise(window);
}

void InputHold::give_up() {
	if (!waiting_) {
		return;
	}
	const std::int64_t window = *waiting_;
	end_wait();
	for (Item &item : queue_) {
		if (item.window == window && item.needs_front) {
			item.dropped = true;
		}
	}
	pump();
}

void InputHold::end_wait() {
	waiting_.reset();
	clock_.cancel();
}

// What the user still holds of a dropped press is in no event, and its release is in none either;
// this goes in the queue's order, so a wheel step dropped twice is two presses and two releases.
void InputHold::remember_dropped(const Item &item) {
	if (std::holds_alternative<RemotePointer>(item.event)) {
		dropped_buttons_ |= item.pressed;
		return;
	}
	dropped_keys_.insert(std::get<RemoteKey>(item.event).keysym);
}

void InputHold::send(const Item &item) {
	if (const auto *pointer = std::get_if<RemotePointer>(&item.event)) {
		send_pointer(item, *pointer);
		return;
	}
	send_key(std::get<RemoteKey>(item.event));
}

// The Mac does not hold a button whose press was dropped: its events go without the button, and the
// event that only lets it go says nothing the Mac does not know.
void InputHold::send_pointer(const Item &item, RemotePointer pointer) {
	const auto lifted = static_cast<std::uint8_t>(item.released & dropped_buttons_);
	dropped_buttons_ &= static_cast<std::uint8_t>(~item.released);
	if (lifted != 0 && lifted == item.released && item.pressed == 0) {
		return;
	}
	pointer.buttons &= static_cast<std::uint8_t>(~dropped_buttons_);
	mac_.pointer(pointer);
}

void InputHold::send_key(RemoteKey key) {
	if (key.down) {
		dropped_keys_.erase(key.keysym);
	} else if (dropped_keys_.erase(key.keysym) != 0) {
		return;
	}
	mac_.key(key);
}

} // namespace remote
