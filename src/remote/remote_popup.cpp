#include "remote/remote_popup.h"

namespace remote {

namespace {

wl::Image picture_of(const WindowImage &image) {
	return {.pixels = image.pixels.data(), .width = image.area.width, .height = image.area.height};
}

} // namespace

RemotePopup::RemotePopup(const RemotePopupSetup &setup)
	: id_(setup.id), place_(setup.place), cut_(setup.cut), keyboard_(setup.input.keyboard), events_(setup.events),
	  held_(setup.input.hold, setup.id, false), input_(setup.input.pointer, setup.input.keys, held_) {
}

// The compositor calls back from the main loop only, so the popup is whole before it can.
RemotePopup::RemotePopup(const RemotePopupSetup &setup, const wl::Window &parent) : RemotePopup(setup) {
	popup_ = std::make_unique<wl::Popup>(setup.display, parent, place_.at, picture_of(setup.image), place_.scale,
		*this, setup.grab_serial);
}

RemotePopup::RemotePopup(const RemotePopupSetup &setup, const RemotePopup &parent) : RemotePopup(setup) {
	popup_ = std::make_unique<wl::Popup>(setup.display, *parent.popup_, place_.at, picture_of(setup.image),
		place_.scale, *this, setup.grab_serial);
}

PointerView RemotePopup::view() const {
	const WindowImage *image = cut_.image(id_);
	if (image == nullptr) {
		return {};
	}
	const wl::Layout &layout = popup_->layout();
	return {
		.content = {layout.x, layout.y, layout.content.width, layout.content.height},
		.shown = image->area,
		.screen_width = image->screen_width,
		.screen_height = image->screen_height,
	};
}

void RemotePopup::pointer_enter(wl::Point at) {
	input_.pointer_enter(view(), at);
}

void RemotePopup::pointer_leave() {
	input_.pointer_leave();
}

void RemotePopup::pointer_motion(wl::Point at) {
	input_.pointer_motion(view(), at);
}

void RemotePopup::pointer_button(std::uint32_t button, bool pressed, std::uint32_t) {
	input_.pointer_button(view(), button, pressed);
}

void RemotePopup::scroll(wl::Axis axis, int steps) {
	input_.scroll(view(), axis, steps);
}

void RemotePopup::keyboard_enter(std::span<const std::uint32_t> held) {
	input_.keyboard_enter(held);
	keyboard_.remote_keyboard_entered();
}

void RemotePopup::keyboard_leave(std::span<const std::uint32_t>) {
	input_.keyboard_leave();
	keyboard_.remote_keyboard_left();
}

void RemotePopup::key(const wl::Key &key) {
	input_.key(key);
}

void RemotePopup::show(const WindowImage &image, const WindowChange &change) {
	damage_.clear();
	for (const PixelArea &area : change.damage) {
		damage_.push_back({area.x, area.y, area.width, area.height});
	}
	popup_->show(picture_of(image), image.scale, damage_);
}

} // namespace remote
