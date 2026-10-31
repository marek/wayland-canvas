#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <variant>

#include "remote/remote_input.h"

namespace remote {

// What the hold needs to know of the Mac's windows, and to ask of it.
class FrontOfMac {
public:
	virtual ~FrontOfMac() = default;
	// The window is the frontmost one on the Mac, by the latest window list.
	virtual bool in_front(std::int64_t window) const = 0;
	// Asks the Mac to bring `window` to the front. The answer comes back as `InputHold::raised`,
	// and the window list shows the window in front when it worked.
	virtual void raise(std::int64_t window) = 0;
};

// The one timeout the hold runs: the session's main loop in the product, a clock the test moves.
class HoldClock {
public:
	virtual ~HoldClock() = default;
	// Runs `function` once after `ms`, in place of what was pending.
	virtual void after(unsigned ms, std::function<void()> function) = 0;
	virtual void cancel() = 0;
};

// Holds the input of a Mac's windows until the window it is for is in front on the Mac
// (docs/intents/apps/remote-desktops.md, Windows one by one). A press or a key going down on a
// window that is not in front asks the Mac to raise it, once, and waits for the window list to show
// it in front, so the click lands on the window the user meant; the input of a window already in
// front passes at once. Whatever comes after a held event, from any window, queues behind it, so
// the Mac sees the input in the order it was typed: the hold only delays input, and never drops or
// reorders it, which would leave a key or a button down on the Mac.
//
// The queue goes, in order, when the window list shows the held window in front. It also goes
// when the raise is answered as failed, after `raise_timeout_ms`, and when a press or a key for
// another window that is not in front begins its own hold: the first window's input is not
// held for a raise nobody waits for, and goes as it is, to whichever window is in front.
// Input for a window whose raise did not show then goes at once, with no second wait, until the
// window is in front or another window's hold begins, so a Mac that cannot raise costs one wait.
class InputHold {
public:
	// How long input waits for a raise to show in the window list before it goes anyway. The
	// test Mac raised a window in 30 to 175 ms and the window-list script polls every 250 ms, so
	// the slowest raise shows in 425 ms; one second is more than twice that, which leaves room for
	// the script's start and a loaded Mac, and costs a raise that never shows (no Accessibility)
	// one second once.
	static constexpr unsigned raise_timeout_ms = 1000;

	InputHold(RemoteInput &mac, FrontOfMac &front, HoldClock &clock,
		unsigned timeout_ms = raise_timeout_ms);
	InputHold(const InputHold &) = delete;
	InputHold &operator=(const InputHold &) = delete;

	// One event of `window`'s input. A press of the left, middle or right button and a key going
	// down need the window in front when `raises` is set; nothing else does, and `raises` is
	// false for what is no window of an app, the menu bar and a menu.
	void pointer(std::int64_t window, bool raises, const RemotePointer &pointer);
	void key(std::int64_t window, bool raises, RemoteKey key);

	// The window list changed: held input whose window is in front goes.
	void list_changed();
	// The raise asked for `window` was answered. One that failed releases what waits for it.
	void raised(std::int64_t window, bool worked);

private:
	struct Item {
		std::int64_t window = 0;
		bool needs_front = false;
		std::variant<RemotePointer, RemoteKey> event;
	};

	void take(Item item);
	void pump();
	// Whether the head of the queue has to wait for its window.
	bool must_wait(const Item &head) const;
	void begin(std::int64_t window);
	// Gives up waiting for the window being raised: its input goes as it is.
	void give_up();
	void end_wait();
	void send(const Item &item);

	RemoteInput &mac_;
	FrontOfMac &front_;
	HoldClock &clock_;
	unsigned timeout_ms_;
	std::deque<Item> queue_;
	// The buttons of the latest pointer event taken, to see which of the next went down.
	std::uint8_t buttons_ = 0;
	// The window whose raise is being waited for.
	std::optional<std::int64_t> waiting_;
	// The window whose raise did not show: its input goes without waiting.
	std::optional<std::int64_t> unraised_;
};

// One window's input, as a RemoteInput that goes through the hold.
class HeldInput : public RemoteInput {
public:
	HeldInput(InputHold &hold, std::int64_t window, bool raises)
		: hold_(hold), window_(window), raises_(raises) {}

	void pointer(const RemotePointer &pointer) override { hold_.pointer(window_, raises_, pointer); }
	void key(RemoteKey key) override { hold_.key(window_, raises_, key); }

private:
	InputHold &hold_;
	std::int64_t window_;
	bool raises_;
};

} // namespace remote
