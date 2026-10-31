#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <span>

namespace remote {

// What a window that leaves the Mac's screen, or comes back to it, needs done here and on the Mac.
class OffScreenEvents {
public:
	virtual ~OffScreenEvents() = default;
	// The Mac took the window off its screen: minimize it here.
	virtual void minimize(std::int64_t window) = 0;
	// The Mac put the window back on its screen by itself: show it here again.
	virtual void show_again(std::int64_t window) = 0;
	// The user restored the window here: bring it back on the Mac.
	virtual void restore_on_mac(std::int64_t window) = 0;
};

// The second a restore is given, a timer of its own for each window.
class RestoreClock {
public:
	virtual ~RestoreClock() = default;
	// Runs `function` once after `ms`, in place of what was pending for `window`.
	virtual void after(std::int64_t window, unsigned ms, std::function<void()> function) = 0;
	// Drops what was pending for `window`. Not from the function that `after` was given.
	virtual void cancel(std::int64_t window) = 0;
};

// One window that is open here, and whether the Mac has it off its screen.
struct WindowStanding {
	std::int64_t window = 0;
	bool hidden = false;
};

// Keeps a window here with its window on the Mac while that leaves the Mac's screen
// (docs/intents/apps/remote-desktops.md, Windows one by one): minimized to the Dock, its app
// hidden, or on another Space. The window list is the Mac's word on where each window is:
//
// - A window the list says is off the screen is minimized here, and shown again here when the
//   list says it is back on the screen.
// - A window minimized here that the compositor then activates is one the user restored here: it
//   is brought back on the Mac. It is minimized here again when the Mac refuses, or when the list
//   does not show it back within `timeout_ms` of the restore, each window having a second of its
//   own.
//
// A restore is the compositor telling the window it is activated after telling it it was not. A
// window that was the activated one when it was minimized is told it still is, which is no restore.
class OffScreenWindows {
public:
	// How long the list may take to show a window the user restored here, from the restore: the
	// raise runs on the Mac and the window-list script polls every 250 ms.
	static constexpr unsigned restore_timeout_ms = 1000;

	OffScreenWindows(OffScreenEvents &events, RestoreClock &clock, unsigned timeout_ms = restore_timeout_ms);
	OffScreenWindows(const OffScreenWindows &) = delete;
	OffScreenWindows &operator=(const OffScreenWindows &) = delete;

	// The windows open here, by the latest window list. A window not named is gone.
	void list(std::span<const WindowStanding> windows);
	// The compositor configured `window`; `activated` says whether it is the focused one.
	void configured(std::int64_t window, bool activated);
	// The raise that brings `window` back on the Mac was answered: a refusal ends the restore.
	void raise_answered(std::int64_t window, bool worked);

private:
	enum class Place {
		// not minimized by the Mac's leaving the screen
		shown,
		// minimized here because the Mac has it off its screen
		away,
		// restored here: the Mac is asked to bring it back
		restoring,
	};

	struct Record {
		Place place = Place::shown;
		bool hidden = false;
		// The compositor's latest word on whether the window is the focused one
		bool active = false;
	};

	// The Mac did not bring the window back: it is as the list says, here as well.
	void as_listed(std::int64_t window, Record &record);
	// The second of `window`'s restore is over.
	void expire(std::int64_t window);

	OffScreenEvents &events_;
	RestoreClock &clock_;
	unsigned timeout_ms_;
	std::map<std::int64_t, Record> records_;
};

} // namespace remote
