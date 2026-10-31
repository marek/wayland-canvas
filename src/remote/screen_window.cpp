#include "remote/screen_window.h"

namespace remote {

ScreenWindow::ScreenWindow(wl::Display &display, const wl::Identity &identity, int scale, Keys keys,
		RemoteInput &input, ScreenEvents &events)
	: scale_(scale), events_(events), input_(pointer_mapper_, keys, input),
	  window_(display, wl::Role::screen, *this, identity) {
}

void ScreenWindow::show(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage) {
	screen_width_ = screen.width;
	screen_height_ = screen.height;
	damage_.clear();
	for (const rfb::Rect &rect : damage) {
		damage_.push_back({rect.x, rect.y, rect.width, rect.height});
	}
	const wl::Image image{.pixels = screen.pixels.data(), .width = screen.width, .height = screen.height};
	window_.show(image, scale_, damage_);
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
	input_.pointer_enter(view(), at);
}

void ScreenWindow::pointer_leave() {
	input_.pointer_leave();
}

void ScreenWindow::pointer_motion(wl::Point at) {
	input_.pointer_motion(view(), at);
}

void ScreenWindow::pointer_button(std::uint32_t button, bool pressed, std::uint32_t) {
	input_.pointer_button(view(), button, pressed);
}

void ScreenWindow::scroll(wl::Axis axis, int steps) {
	input_.scroll(view(), axis, steps);
}

void ScreenWindow::keyboard_enter(std::span<const std::uint32_t> held) {
	input_.keyboard_enter(held);
	events_.screen_keyboard_entered();
}

void ScreenWindow::keyboard_leave(std::span<const std::uint32_t>) {
	input_.keyboard_leave();
	events_.screen_keyboard_left();
}

void ScreenWindow::key(const wl::Key &key) {
	input_.key(key);
}

// The first configure comes with the picture on screen, so the window is mapped by the time it
// asks to be fullscreen, and the compositor places it as an open window that went fullscreen.
void ScreenWindow::configure(const wl::Configure &configure) {
	if (asked_fullscreen_ || screen_width_ == 0) {
		return;
	}
	asked_fullscreen_ = true;
	// a window the compositor restored fullscreen has nothing to ask
	if (!configure.fullscreen) {
		window_.set_fullscreen(true);
	}
}

void ScreenWindow::close() {
	events_.screen_closed();
}

} // namespace remote
