#include "remote/wayland/popup.h"
#include <algorithm>

namespace remote::wl {

const xdg_surface_listener Popup::surface_listener = {
	.configure = [](void *data, xdg_surface *, std::uint32_t serial) {
		static_cast<Popup *>(data)->configure_surface(serial);
	},
};

const xdg_popup_listener Popup::popup_listener = {
	.configure = [](void *data, xdg_popup *, std::int32_t x, std::int32_t y, std::int32_t width,
					std::int32_t height) {
		static_cast<Popup *>(data)->pending_ = {x, y, width, height};
	},
	.popup_done = [](void *data, xdg_popup *) {
		static_cast<Popup *>(data)->events_.done();
	},
	.repositioned = [](void *, xdg_popup *, std::uint32_t) {},
};

Popup::Popup(Display &display, Window &parent, Point at, const Image &image, int scale,
		PopupEvents &events, std::uint32_t grab_serial) :
	Popup(display, parent.xdg(), at, image, scale, events, grab_serial) {
}

Popup::Popup(Display &display, Popup &parent, Point at, const Image &image, int scale,
		PopupEvents &events, std::uint32_t grab_serial) :
	Popup(display, parent.xdg(), at, image, scale, events, grab_serial) {
}

Popup::Popup(Display &display, xdg_surface *parent, Point at, const Image &image, int scale,
		PopupEvents &events, std::uint32_t grab_serial) :
	events_(events),
	surface_(wl_compositor_create_surface(display.globals().compositor)),
	viewport_(wp_viewporter_get_viewport(display.globals().viewporter, surface_.get())),
	route_(display, surface_.get(), events),
	picture_(display.globals().shm, surface_.get(), viewport_.get()),
	xdg_(xdg_wm_base_get_xdg_surface(display.globals().wm_base, surface_.get())) {
	xdg_surface_add_listener(xdg_.get(), &surface_listener, this);
	picture_.stage(image, scale, {});
	Layout natural = fit_picture({image.width, image.height}, scale, {});

	xdg_positioner *positioner = xdg_wm_base_create_positioner(display.globals().wm_base);
	xdg_positioner_set_size(positioner, std::max(natural.window.width, 1),
		std::max(natural.window.height, 1));
	xdg_positioner_set_anchor_rect(positioner, static_cast<int>(at.x), static_cast<int>(at.y), 1, 1);
	xdg_positioner_set_anchor(positioner, XDG_POSITIONER_ANCHOR_TOP_LEFT);
	xdg_positioner_set_gravity(positioner, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
	xdg_positioner_set_constraint_adjustment(positioner,
		XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y
		| XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_Y);
	popup_.reset(xdg_surface_get_popup(xdg_.get(), parent, positioner));
	xdg_positioner_destroy(positioner);
	xdg_popup_add_listener(popup_.get(), &popup_listener, this);
	xdg_popup_grab(popup_.get(), display.globals().seat, grab_serial);
	wl_surface_commit(surface_.get());
}

Popup::~Popup() = default;

bool Popup::show(const Image &image, int scale, std::span<const Rect> damage) {
	if (!picture_.stage(image, scale, damage)) {
		return false;
	}
	present();
	return true;
}

void Popup::configure_surface(std::uint32_t serial) {
	xdg_surface_ack_configure(xdg_.get(), serial);
	configured_ = true;
	placed_ = pending_;
	present();
	events_.configure(placed_);
}

void Popup::present() {
	if (!configured_ || !picture_.has_picture()) {
		return;
	}
	layout_ = fit_picture(picture_.size(), picture_.scale(), {placed_.width, placed_.height});
	// A popup is its picture: no bars, so the surface is the content.
	layout_.window = layout_.content;
	layout_.x = layout_.y = 0;
	picture_.attach(layout_.content);
	if (layout_.content != applied_size_) {
		applied_size_ = layout_.content;
		xdg_surface_set_window_geometry(xdg_.get(), 0, 0, layout_.content.width, layout_.content.height);
	}
	wl_surface_commit(surface_.get());
}

} // namespace remote::wl
