#pragma once

#include <cstdint>
#include <span>
#include <string>
#include "remote/wayland/types.h"

namespace remote::wl {

// What the seat tells a window or a popup. Coordinates are the surface's own,
// in logical pixels.
class SurfaceEvents {
public:
	virtual ~SurfaceEvents() = default;
	virtual void pointer_enter(Point at) = 0;
	virtual void pointer_leave() = 0;
	virtual void pointer_motion(Point at) = 0;
	// `button` is a linux code (BTN_LEFT); `serial` is what a popup's grab names.
	virtual void pointer_button(std::uint32_t button, bool pressed, std::uint32_t serial) = 0;
	// Wheel steps, positive down and to the right: a wheel's notches as they
	// come, a touchpad's finger travel gathered into steps of a fixed
	// distance (scroll.h).
	virtual void scroll(Axis axis, int steps) = 0;
	// `held` are the evdev codes of the keys pressed as the keyboard comes in: the remote has
	// to be told the modifiers among them are down.
	virtual void keyboard_enter(std::span<const std::uint32_t> held) = 0;
	// `held` are the keysyms of the keys pressed here and not yet released:
	// the remote has to be told they are up.
	virtual void keyboard_leave(std::span<const std::uint32_t> held) = 0;
	virtual void key(const Key &key) = 0;
};

class WindowEvents : public SurfaceEvents {
public:
	virtual void configure(const Configure &configure) = 0;
	virtual void close() = 0;
};

class PopupEvents : public SurfaceEvents {
public:
	// Where the compositor put the popup, in its parent's coordinates.
	virtual void configure(Rect placed) = 0;
	// The compositor dismissed the popup; it is to be destroyed.
	virtual void done() = 0;
};

// The connection and the seat's own events.
class DisplayEvents {
public:
	virtual ~DisplayEvents() = default;
	// Once, from the main loop: the connection is gone, and `reason` is a sentence.
	virtual void connection_lost(std::string reason) = 0;
	// Key repeat is the client's to do: `rate` keys a second after `delay_ms`;
	// a rate of 0 turns it off.
	virtual void repeat_info(int rate, int delay_ms) = 0;
	// The selection is another client's and now offers text, or no longer
	// does; `Display::read_clipboard` fetches it. Told on every selection
	// that is not the one `Display::own_clipboard` made.
	virtual void selection_changed(bool offers_text) = 0;
	// Another client took the selection this client owned.
	virtual void selection_lost() = 0;
};

} // namespace remote::wl
