#include "remote/screen_window.h"

namespace remote {

namespace {

constexpr const char *app_id = "wayland-canvas-remote";

} // namespace

ScreenWindow::ScreenWindow(wl::Display &display, std::string_view title, Keys keys,
		RemoteInput &input, ScreenEvents &events)
	: input_(input), events_(events), key_mapper_(keys),
	  window_(display, wl::Role::screen, *this) {
	window_.set_title(title);
	window_.set_app_id(app_id);
}

void ScreenWindow::show(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage) {
	screen_width_ = screen.width;
	screen_height_ = screen.height;
	damage_.clear();
	for (const rfb::Rect &rect : damage) {
		damage_.push_back({rect.x, rect.y, rect.width, rect.height});
	}
	const wl::Image image{.pixels = screen.pixels.data(), .width = screen.width, .height = screen.height};
	// a scale of 1: the Mac's density is not known from its screen alone
	window_.show(image, 1, damage_);
}

PointerView ScreenWindow::view() const {
	const wl::Layout &layout = window_.layout();
	return {
		.content = {layout.x, layout.y, layout.content.width, layout.content.height},
		.shown = {0, 0, screen_width_, screen_height_},
		.screen_width = screen_width_,
		.screen_height = screen_height_,
	};
}

void ScreenWindow::pointer_enter(wl::Point at) {
	pointer_motion(at);
}

void ScreenWindow::pointer_leave() {
	if (const std::optional<RemotePointer> lifted = pointer_mapper_.release_buttons()) {
		send_pointer(*lifted);
	}
}

void ScreenWindow::pointer_motion(wl::Point at) {
	const PointerView shown = view();
	if (shown.content.empty()) {
		return;
	}
	send_pointer(pointer_mapper_.motion(shown, at.x, at.y));
}

void ScreenWindow::pointer_button(std::uint32_t button, bool pressed, std::uint32_t) {
	if (const std::optional<RemotePointer> changed = pointer_mapper_.button(button, pressed)) {
		send_pointer(*changed);
	}
}

void ScreenWindow::scroll(wl::Axis axis, int steps) {
	pointer_mapper_.wheel(axis == wl::Axis::vertical ? WheelAxis::vertical : WheelAxis::horizontal,
		steps, [this](const RemotePointer &pointer) { send_pointer(pointer); });
}

void ScreenWindow::keyboard_enter() {
	events_.screen_keyboard_entered();
}

void ScreenWindow::keyboard_leave(std::span<const std::uint32_t>) {
	// the mapper knows which keys it sent down, and lifts those
	key_mapper_.release_all([this](RemoteKey key) { input_.key(key); });
	events_.screen_keyboard_left();
}

void ScreenWindow::key(const wl::Key &key) {
	if (key.state == nullptr) {
		return;
	}
	key_mapper_.key(*key.state, key.xkb_code, key.pressed, [this](RemoteKey sent) { input_.key(sent); });
}

// The first configure comes with the picture on screen, so the window is mapped by the time it
// asks to be fullscreen, and the compositor places it as an open window that went fullscreen.
void ScreenWindow::configure(const wl::Configure &) {
	if (asked_fullscreen_ || screen_width_ == 0) {
		return;
	}
	asked_fullscreen_ = true;
	window_.set_fullscreen(true);
}

void ScreenWindow::close() {
	events_.screen_closed();
}

} // namespace remote
