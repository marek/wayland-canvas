#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <set>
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
// (docs/intents/apps/remote-desktops.md, Windows one by one). A press, a wheel step or a key going
// down on a window that is not in front asks the Mac to raise it, once, and waits for the window
// list to show it in front, so the click lands on the window the user meant; the input of a window
// already in front passes at once. Whatever comes after a held event, from any window, queues behind
// it, so the Mac sees the input in the order it was typed.
//
// The queue goes, in order, when the window list shows the held window in front. When the raise is
// answered as failed (which includes a window the Mac no longer lists), after `raise_timeout_ms`, or
// when a press or a key for another window that is not in front begins its own hold, what was held
// cannot reach its window: the presses, wheel steps and key downs queued for that window are dropped,
// and so is the release that comes for each, so nothing comes up on the Mac that did not go down
// there. The rest of the queue goes. The window's next press or key asks for a raise again.
class InputHold {
public:
	// How long input waits for a raise to show in the window list before it is dropped. The
	// test Mac raised a window in 30 to 175 ms and the window-list script polls every 250 ms, so
	// the slowest raise shows in 425 ms; one second is more than twice that, which leaves room for
	// the script's start and a loaded Mac.
	static constexpr unsigned raise_timeout_ms = 1000;

	InputHold(RemoteInput &mac, FrontOfMac &front, HoldClock &clock,
		unsigned timeout_ms = raise_timeout_ms);
	InputHold(const InputHold &) = delete;
	InputHold &operator=(const InputHold &) = delete;

	// One event of `window`'s input. A button or a wheel step going down and a key going down
	// need the window in front when `raises` is set; nothing else does, and `raises` is false for
	// what is no window of an app, the menu bar and a menu.
	void pointer(std::int64_t window, bool raises, const RemotePointer &pointer);
	void key(std::int64_t window, bool raises, RemoteKey key);

	// The window list changed: held input whose window is in front goes.
	void list_changed();
	// The raise asked for `window` was answered. One that failed ends the wait for it.
	void raised(std::int64_t window, bool worked);
	// Whether input is waiting for the raise of `window`.
	bool waiting_for(std::int64_t window) const { return waiting_ == window; }
	// Ends what waits and waits for nothing, for when the windows the input was for are gone: a
	// down whose window is not in front is dropped with its up, every other event goes in order.
	void flush();

private:
	struct Item {
		std::int64_t window = 0;
		bool needs_front = false;
		// Its window is not in front and will not be: it goes to no one.
		bool dropped = false;
		// What a pointer event puts down and lets go, as bits of `RemotePointer::buttons`.
		std::uint8_t pressed = 0, released = 0;
		std::variant<RemotePointer, RemoteKey> event;
	};

	void take(Item item);
	void pump();
	// Whether the head of the queue has to wait for its window.
	bool must_wait(const Item &head) const;
	void begin(std::int64_t window);
	// Ends the wait for the window being raised, and drops what it held that needs it in front.
	void give_up();
	void end_wait();
	void remember_dropped(const Item &item);
	void send(const Item &item);
	void send_pointer(const Item &item, RemotePointer pointer);
	void send_key(RemoteKey key);

	RemoteInput &mac_;
	FrontOfMac &front_;
	HoldClock &clock_;
	unsigned timeout_ms_;
	std::deque<Item> queue_;
	// The buttons of the latest pointer event taken, to see which of the next went down.
	std::uint8_t buttons_ = 0;
	// The window whose raise is being waited for.
	std::optional<std::int64_t> waiting_;
	// The buttons and the keys the user holds whose press was dropped: the Mac does not hold them,
	// so they go in no event and their release goes in none.
	std::uint8_t dropped_buttons_ = 0;
	std::set<std::uint32_t> dropped_keys_;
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
