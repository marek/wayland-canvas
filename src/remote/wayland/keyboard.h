#pragma once

#include <cstdint>
#include <memory>
#include <vector>
#include <xkbcommon/xkbcommon.h>
#include "remote/wayland/events.h"
#include "remote/wayland/protocol.h"
#include "remote/wayland/surface_route.h"

namespace remote::wl {

class Seat;

// The seat's keyboard on the compositor's keymap: each key is told to the
// window that has the keyboard as a keysym with the modifiers then held.
class Keyboard {
public:
	Keyboard(Seat &seat, wl_keyboard *keyboard, DisplayEvents &events);

	void forget(const SurfaceRoute *route);
	// The surface that has the keyboard; null when none of the display's has it.
	wl_surface *focused_surface() const { return focus_ != nullptr ? focus_->surface() : nullptr; }

private:
	static const wl_keyboard_listener listener;

	struct Held {
		std::uint32_t code = 0;
		std::uint32_t keysym = 0;
	};

	void keymap(std::uint32_t format, int fd, std::uint32_t size);
	void enter(std::uint32_t serial, wl_surface *surface, const wl_array *keys);
	void leave(std::uint32_t serial, wl_surface *surface);
	// Tells the surface that has the keyboard it has lost it, with the keys pressed there.
	void let_go();
	void key(std::uint32_t serial, std::uint32_t code, std::uint32_t state);
	void modifiers(std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked,
		std::uint32_t group);
	Modifiers active_modifiers() const;

	struct ContextDeleter {
		void operator()(xkb_context *context) const { xkb_context_unref(context); }
	};
	struct KeymapDeleter {
		void operator()(xkb_keymap *keymap) const { xkb_keymap_unref(keymap); }
	};
	struct StateDeleter {
		void operator()(xkb_state *state) const { xkb_state_unref(state); }
	};

	Seat &seat_;
	KeyboardPtr keyboard_;
	DisplayEvents &events_;
	std::unique_ptr<xkb_context, ContextDeleter> context_;
	std::unique_ptr<xkb_keymap, KeymapDeleter> keymap_;
	std::unique_ptr<xkb_state, StateDeleter> state_;
	SurfaceRoute *focus_ = nullptr;
	std::vector<Held> held_; // pressed with the keyboard here, and not yet released
};

} // namespace remote::wl
