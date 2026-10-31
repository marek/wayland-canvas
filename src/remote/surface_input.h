#pragma once

#include <cstdint>
#include <span>

#include "remote/key_mapper.h"
#include "remote/pointer_mapper.h"
#include "remote/remote_input.h"
#include "remote/wayland/types.h"

namespace remote {

// What one surface of the session does with the pointer and the keys the compositor gives it:
// they become the remote's pointer and key events, which go to `input`. The pointer is the
// remote's one, so its mapper is shared by the surfaces of a session; each surface keeps the keys
// it sent down.
class SurfaceInput {
public:
	SurfaceInput(PointerMapper &pointer, Keys keys, RemoteInput &input)
		: pointer_(pointer), key_mapper_(keys), input_(input) {}

	// `view` is where the surface's picture lies, read by the caller at each event: nothing is
	// sent while its content is empty, but the release of a button, which lets go of what the
	// Mac holds.
	void pointer_enter(const PointerView &view, wl::Point at) { pointer_motion(view, at); }
	void pointer_leave();
	void pointer_motion(const PointerView &view, wl::Point at);
	void pointer_button(const PointerView &view, std::uint32_t button, bool pressed);
	void scroll(const PointerView &view, wl::Axis axis, int steps);
	// Presses the modifiers the keyboard came in with, which the user still holds.
	void keyboard_enter(std::span<const std::uint32_t> held);
	// Lifts every key this surface sent down.
	void keyboard_leave();
	void key(const wl::Key &key);

private:
	PointerMapper &pointer_;
	KeyMapper key_mapper_;
	RemoteInput &input_;
};

} // namespace remote
