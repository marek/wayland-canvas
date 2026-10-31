#include "remote/wayland/window.h"
#include <algorithm>
#include <cstring>
#include <string>

namespace remote::wl {

const xdg_surface_listener Window::surface_listener = {
	.configure = [](void *data, xdg_surface *, std::uint32_t serial) {
		static_cast<Window *>(data)->configure_surface(serial);
	},
};

const xdg_toplevel_listener Window::toplevel_listener = {
	.configure = [](void *data, xdg_toplevel *, std::int32_t width, std::int32_t height,
					wl_array *states) {
		static_cast<Window *>(data)->configure_toplevel({width, height}, states);
	},
	.close = [](void *data, xdg_toplevel *) {
		static_cast<Window *>(data)->events_.close();
	},
	.configure_bounds = [](void *, xdg_toplevel *, std::int32_t, std::int32_t) {},
	.wm_capabilities = [](void *, xdg_toplevel *, wl_array *) {},
};

// An activation request: the compositor's token for it is a callback away.
struct Window::TokenRequest {
	Window *window = nullptr;
	ActivationTokenPtr token;
};

Window::Window(Display &display, Role role, WindowEvents &events, const Identity &identity) :
	display_(display), role_(role), events_(events),
	surface_(wl_compositor_create_surface(display.globals().compositor)),
	viewport_(wp_viewporter_get_viewport(display.globals().viewporter, surface_.get())),
	picture_surface_(wl_compositor_create_surface(display.globals().compositor)),
	picture_viewport_(wp_viewporter_get_viewport(display.globals().viewporter, picture_surface_.get())),
	subsurface_(wl_subcompositor_get_subsurface(display.globals().subcompositor,
		picture_surface_.get(), surface_.get())),
	surface_route_(display, surface_.get(), events),
	picture_route_(display, picture_surface_.get(), events),
	picture_(display.globals().shm, picture_surface_.get(), picture_viewport_.get()),
	xdg_(xdg_wm_base_get_xdg_surface(display.globals().wm_base, surface_.get())),
	toplevel_(xdg_surface_get_toplevel(xdg_.get())) {
	xdg_surface_add_listener(xdg_.get(), &surface_listener, this);
	xdg_toplevel_add_listener(toplevel_.get(), &toplevel_listener, this);
	if (!identity.title.empty()) {
		set_title(identity.title);
	}
	if (!identity.app_id.empty()) {
		set_app_id(identity.app_id);
	}
	if (identity.session != nullptr) {
		toplevel_session_.reset(identity.session->name(toplevel_.get(), identity.name));
	}
	// A window the remote drew the frame of negotiates nothing: no bar is added to it.
	if (role == Role::screen) {
		decoration_.reset(zxdg_decoration_manager_v1_get_toplevel_decoration(
			display.globals().decorations, toplevel_.get()));
		zxdg_toplevel_decoration_v1_set_mode(decoration_.get(),
			ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
	}
	wl_surface_commit(surface_.get());
}

Window::~Window() = default;

void Window::set_title(std::string_view title) {
	xdg_toplevel_set_title(toplevel_.get(), std::string(title).c_str());
}

void Window::set_app_id(std::string_view app_id) {
	xdg_toplevel_set_app_id(toplevel_.get(), std::string(app_id).c_str());
}

void Window::set_background(std::uint32_t xrgb) {
	background_ = xrgb;
	background_painted_ = false;
	present();
}

void Window::set_fullscreen(bool fullscreen) {
	if (fullscreen) {
		xdg_toplevel_set_fullscreen(toplevel_.get(), nullptr);
		return;
	}
	xdg_toplevel_unset_fullscreen(toplevel_.get());
}

void Window::set_minimized() {
	xdg_toplevel_set_minimized(toplevel_.get());
}

void Window::activate(std::uint32_t serial) {
	xdg_activation_v1 *manager = display_.globals().activation;
	wl_surface *keyboard = display_.keyboard_surface();
	if (manager == nullptr || keyboard == nullptr) {
		return;
	}
	static const xdg_activation_token_v1_listener listener = {
		.done = [](void *data, xdg_activation_token_v1 *, const char *token) {
			const auto *request = static_cast<const TokenRequest *>(data);
			request->window->token_done(request, token);
		},
	};
	tokens_.push_back(std::make_unique<TokenRequest>());
	TokenRequest &request = *tokens_.back();
	request.window = this;
	request.token.reset(xdg_activation_v1_get_activation_token(manager));
	xdg_activation_token_v1_add_listener(request.token.get(), &listener, &request);
	xdg_activation_token_v1_set_serial(request.token.get(), serial, display_.globals().seat);
	xdg_activation_token_v1_set_surface(request.token.get(), keyboard);
	xdg_activation_token_v1_commit(request.token.get());
}

void Window::token_done(const TokenRequest *request, const char *token) {
	xdg_activation_v1_activate(display_.globals().activation, token, surface_.get());
	std::erase_if(tokens_, [request](const std::unique_ptr<TokenRequest> &held) {
		return held.get() == request;
	});
}

void Window::keep_natural_size() {
	natural_ = true;
	configured_size_ = {};
	present();
}

bool Window::set_icon(std::span<const Icon> icons) {
	xdg_toplevel_icon_manager_v1 *manager = display_.globals().icons;
	if (manager == nullptr) {
		return false;
	}
	if (icons.empty()) {
		icon_buffers_.clear();
		xdg_toplevel_icon_manager_v1_set_icon(manager, toplevel_.get(), nullptr);
		wl_surface_commit(surface_.get());
		return true;
	}
	std::vector<std::unique_ptr<ShmBuffer>> buffers;
	for (const Icon &icon : icons) {
		std::size_t pixels = static_cast<std::size_t>(std::max(icon.size, 0)) * static_cast<std::size_t>(std::max(icon.size, 0));
		if (pixels == 0 || icon.argb.size() < pixels) {
			return false;
		}
		buffers.push_back(ShmBuffer::create(display_.globals().shm, {icon.size, icon.size},
			ShmBuffer::Format::argb));
		if (buffers.back() == nullptr) {
			return false;
		}
		std::memcpy(buffers.back()->pixels(), icon.argb.data(), pixels * sizeof(std::uint32_t));
	}
	xdg_toplevel_icon_v1 *made = xdg_toplevel_icon_manager_v1_create_icon(manager);
	for (std::size_t i = 0; i < icons.size(); i++) {
		xdg_toplevel_icon_v1_add_buffer(made, buffers[i]->buffer(), std::max(icons[i].scale, 1));
	}
	xdg_toplevel_icon_manager_v1_set_icon(manager, toplevel_.get(), made);
	xdg_toplevel_icon_v1_destroy(made);
	icon_buffers_ = std::move(buffers);
	wl_surface_commit(surface_.get());
	return true;
}

bool Window::show(const Image &image, int scale, std::span<const Rect> damage) {
	if (!picture_.stage(image, scale, damage)) {
		return false;
	}
	present();
	return true;
}

void Window::configure_toplevel(Size size, const wl_array *states) {
	pending_ = {.size = size};
	const char *end = static_cast<const char *>(states->data) + states->size;
	for (const std::uint32_t *state = static_cast<const std::uint32_t *>(states->data);
			reinterpret_cast<const char *>(state) < end; state++) {
		pending_.fullscreen |= *state == XDG_TOPLEVEL_STATE_FULLSCREEN;
		pending_.maximized |= *state == XDG_TOPLEVEL_STATE_MAXIMIZED;
		pending_.activated |= *state == XDG_TOPLEVEL_STATE_ACTIVATED;
	}
}

void Window::configure_surface(std::uint32_t serial) {
	xdg_surface_ack_configure(xdg_.get(), serial);
	configured_ = true;
	// the compositor's size is repeated by every later configure: only a new one overrides
	if (pending_.size != compositor_size_) {
		natural_ = false;
	}
	compositor_size_ = pending_.size;
	configured_size_ = natural_ ? Size{} : pending_.size;
	present();
	events_.configure(pending_);
}

// The bars: a single pixel of the colour, drawn at the window's size.
void Window::paint_background() {
	if (background_painted_) {
		return;
	}
	background_buffer_ = ShmBuffer::create(display_.globals().shm, {1, 1}, ShmBuffer::Format::xrgb);
	if (background_buffer_ == nullptr) {
		return;
	}
	background_painted_ = true;
	*background_buffer_->pixels() = role_ == Role::screen ? 0 : background_;
	wl_surface_attach(surface_.get(), background_buffer_->buffer(), 0, 0);
	wl_surface_damage_buffer(surface_.get(), 0, 0, 1, 1);
	applied_window_ = {};
}

// Puts the picture on screen at the size the compositor asked for. The
// picture's surface is a subsurface that takes effect with the window's commit.
void Window::present() {
	if (!configured_) {
		return;
	}
	if (!picture_.has_picture()) {
		wl_surface_commit(surface_.get());
		return;
	}
	layout_ = fit_picture(picture_.size(), picture_.scale(), configured_size_);
	paint_background();
	picture_route_.offset = {static_cast<double>(layout_.x), static_cast<double>(layout_.y)};
	wl_subsurface_set_position(subsurface_.get(), layout_.x, layout_.y);
	picture_.attach(layout_.content);
	wl_surface_commit(picture_surface_.get());
	if (layout_.window != applied_window_) {
		applied_window_ = layout_.window;
		wp_viewport_set_destination(viewport_.get(), layout_.window.width, layout_.window.height);
		xdg_surface_set_window_geometry(xdg_.get(), 0, 0, layout_.window.width, layout_.window.height);
		wl_surface_damage_buffer(surface_.get(), 0, 0, 1, 1);
	}
	wl_surface_commit(surface_.get());
}

} // namespace remote::wl
