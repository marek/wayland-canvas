#include "remote/remote_window.h"

namespace remote {

RemoteWindow::RemoteWindow(wl::Display &display, std::int64_t id, int pid, const wl::Identity &identity,
		const WindowCut &cut, const RemoteWindowInput &input, RemoteWindowEvents &events)
	: id_(id), pid_(pid), cut_(cut), requests_(input.requests), events_(events), title_(identity.title),
	  held_(input.hold, id, input.raises), input_(input.pointer, input.keys, held_),
	  window_(display, wl::Role::remote_drawn, *this, identity) {
}

// A size other than the picture's, and other than the last the compositor asked, is the user
// sizing the window: the Mac's window is to be that size. The compositor repeats its size in later
// configures, which are no new asking.
void RemoteWindow::configure(const wl::Configure &configure) {
	requests_.activation_told(id_, configure.activated);
	const wl::Size asked = configure.size;
	if (asked == compositor_size_) {
		return;
	}
	compositor_size_ = asked;
	if (asked.width <= 0 || asked.height <= 0 || width_ <= 0) {
		return;
	}
	if (asked.width * scale_ == width_ && asked.height * scale_ == height_) {
		return;
	}
	requests_.resize_requested(id_, asked.width, asked.height);
}

// The compositor goes on repeating the size the Mac refused in later configures (the focus moving
// is one), so the size stays known: only another size is the user sizing the window again.
void RemoteWindow::use_mac_size() {
	window_.keep_natural_size();
}

PointerView RemoteWindow::view() const {
	const WindowImage *image = cut_.image(id_);
	if (image == nullptr) {
		return {};
	}
	const wl::Layout &layout = window_.layout();
	return {
		.content = {layout.x, layout.y, layout.content.width, layout.content.height},
		.shown = image->area,
		.screen_width = image->screen_width,
		.screen_height = image->screen_height,
	};
}

void RemoteWindow::pointer_enter(wl::Point at) {
	input_.pointer_enter(view(), at);
}

void RemoteWindow::pointer_leave() {
	input_.pointer_leave();
}

void RemoteWindow::pointer_motion(wl::Point at) {
	input_.pointer_motion(view(), at);
}

void RemoteWindow::pointer_button(std::uint32_t button, bool pressed, std::uint32_t) {
	input_.pointer_button(view(), button, pressed);
}

void RemoteWindow::scroll(wl::Axis axis, int steps) {
	input_.scroll(view(), axis, steps);
}

void RemoteWindow::keyboard_enter(std::span<const std::uint32_t> held) {
	input_.keyboard_enter(held);
	events_.remote_keyboard_entered();
}

void RemoteWindow::keyboard_leave(std::span<const std::uint32_t>) {
	input_.keyboard_leave();
	events_.remote_keyboard_left();
}

void RemoteWindow::key(const wl::Key &key) {
	input_.key(key);
}

void RemoteWindow::retitle(std::string_view title) {
	if (title == title_) {
		return;
	}
	title_ = title;
	window_.set_title(title);
}

void RemoteWindow::show(const WindowImage &image, const WindowChange &change) {
	damage_.clear();
	for (const PixelArea &area : change.damage) {
		damage_.push_back({area.x, area.y, area.width, area.height});
	}
	const bool resized = width_ != image.area.width || height_ != image.area.height || scale_ != image.scale;
	// the first picture sizes the window as any new one; a later size is the Mac's to change
	if (resized && width_ > 0) {
		window_.keep_natural_size();
	}
	width_ = image.area.width;
	height_ = image.area.height;
	scale_ = image.scale;
	const wl::Image picture{.pixels = image.pixels.data(), .width = width_, .height = height_};
	window_.show(picture, scale_, damage_);
}

} // namespace remote
