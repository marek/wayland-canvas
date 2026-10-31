#include "remote/surface_input.h"

namespace remote {

void SurfaceInput::pointer_leave() {
	if (const std::optional<RemotePointer> lifted = pointer_.release_buttons()) {
		input_.pointer(*lifted);
	}
}

void SurfaceInput::pointer_motion(const PointerView &view, wl::Point at) {
	if (view.content.empty()) {
		return;
	}
	input_.pointer(pointer_.motion(view, at.x, at.y));
}

// A press has no pixel to land on while the surface shows no picture: it would go at the
// pointer's last place, over another window. A release goes, as it lets go of what is held.
void SurfaceInput::pointer_button(const PointerView &view, std::uint32_t button, bool pressed) {
	if (pressed && view.content.empty()) {
		return;
	}
	if (const std::optional<RemotePointer> changed = pointer_.button(button, pressed)) {
		input_.pointer(*changed);
	}
}

void SurfaceInput::scroll(const PointerView &view, wl::Axis axis, int steps) {
	if (view.content.empty()) {
		return;
	}
	pointer_.wheel(axis == wl::Axis::vertical ? WheelAxis::vertical : WheelAxis::horizontal, steps,
		[this](const RemotePointer &pointer) { input_.pointer(pointer); });
}

void SurfaceInput::keyboard_enter(std::span<const std::uint32_t> held) {
	key_mapper_.hold_modifiers(held, [this](RemoteKey key) { input_.key(key); });
}

// the mapper knows which keys it sent down, and lifts those
void SurfaceInput::keyboard_leave() {
	key_mapper_.release_all([this](RemoteKey key) { input_.key(key); });
}

void SurfaceInput::key(const wl::Key &key) {
	if (key.state == nullptr) {
		return;
	}
	key_mapper_.key(*key.state, key.xkb_code, key.pressed, [this](RemoteKey sent) { input_.key(sent); });
}

} // namespace remote
