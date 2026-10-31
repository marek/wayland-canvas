#pragma once

// What the stand-in Mac logged (tests/scenarios/remote-standins/README.md, the log): the input
// mac.py received, and the raise, close and resize commands bin/ssh ran, in the order they
// happened.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace harness {

struct MacEvent {
	enum class Kind { pointer, key, raise, close, resize };

	Kind kind = Kind::pointer;
	// pointer: the Mac pixel and the buttons held, as RFB's mask
	int x = 0, y = 0, buttons = 0;
	// key
	unsigned keysym = 0;
	bool down = false;
	// raise, close and resize: the window, in the app of `pid`; resize also the size it was asked
	int pid = 0, window = 0, width = 0, height = 0;
	// whether the Mac took the command
	bool ok = false;
};

// The events in the log at `path`, the lines of other kinds left out.
std::vector<MacEvent> mac_events(const std::string &path);

// The keysyms of the key events of `events` from index `from` on, each with whether it went down.
using KeyRun = std::vector<std::pair<unsigned, bool>>;

// Whether the key events from index `from` on hold `run` one right after the other.
bool keys_hold(const std::vector<MacEvent> &events, std::size_t from, const KeyRun &run);

// Whether a pointer event from index `from` on has the Mac pixel (x, y), give or take `slack`
// pixels, with exactly `buttons` held.
bool pointer_was(const std::vector<MacEvent> &events, std::size_t from, int x, int y, int buttons, int slack = 1);

// Whether a pointer event from index `from` on has the Mac pixel (x, y), give or take a pixel, with
// exactly the buttons `held`, and a later one is there with exactly `then`: a press, and the
// release after it, not a motion before.
bool pointer_then(const std::vector<MacEvent> &events, std::size_t from, int x, int y, int held, int then);

// Whether every key that went down from index `from` on came up, and the last pointer event holds
// no button.
bool all_let_go(const std::vector<MacEvent> &events, std::size_t from);

// How many pointer events from index `from` on hold exactly `buttons`.
int pointers_with(const std::vector<MacEvent> &events, std::size_t from, int buttons);

// Whether every pointer event from index `from` on is at the Mac pixel (x, y), give or take `slack`
// pixels.
bool pointers_all_at(const std::vector<MacEvent> &events, std::size_t from, int x, int y, int slack = 1);

} // namespace harness
