#include "remote/wayland/keyboard.h"
#include <algorithm>
#include <sys/mman.h>
#include <unistd.h>
#include "remote/wayland/seat.h"

namespace remote::wl {

namespace {

// libxkbcommon numbers keys by their evdev code plus 8.
constexpr std::uint32_t evdev_offset = 8;

} // namespace

const wl_keyboard_listener Keyboard::listener = {
	.keymap = [](void *data, wl_keyboard *, std::uint32_t format, int fd, std::uint32_t size) {
		static_cast<Keyboard *>(data)->keymap(format, fd, size);
	},
	.enter = [](void *data, wl_keyboard *, std::uint32_t serial, wl_surface *surface, wl_array *keys) {
		static_cast<Keyboard *>(data)->enter(serial, surface, keys);
	},
	.leave = [](void *data, wl_keyboard *, std::uint32_t serial, wl_surface *surface) {
		static_cast<Keyboard *>(data)->leave(serial, surface);
	},
	.key = [](void *data, wl_keyboard *, std::uint32_t serial, std::uint32_t,
			  std::uint32_t code, std::uint32_t state) {
		static_cast<Keyboard *>(data)->key(serial, code, state);
	},
	.modifiers = [](void *data, wl_keyboard *, std::uint32_t, std::uint32_t depressed,
					std::uint32_t latched, std::uint32_t locked, std::uint32_t group) {
		static_cast<Keyboard *>(data)->modifiers(depressed, latched, locked, group);
	},
	.repeat_info = [](void *data, wl_keyboard *, std::int32_t rate, std::int32_t delay) {
		static_cast<Keyboard *>(data)->events_.repeat_info(rate, delay);
	},
};

Keyboard::Keyboard(Seat &seat, wl_keyboard *keyboard, DisplayEvents &events) :
	seat_(seat), keyboard_(keyboard), events_(events),
	context_(xkb_context_new(XKB_CONTEXT_NO_FLAGS)) {
	wl_keyboard_add_listener(keyboard, &listener, this);
}

void Keyboard::forget(const SurfaceRoute *route) {
	if (focus_ == route) {
		let_go();
	}
}

void Keyboard::keymap(std::uint32_t format, int fd, std::uint32_t size) {
	if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || context_ == nullptr) {
		close(fd);
		return;
	}
	void *text = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	if (text == MAP_FAILED) {
		return;
	}
	// The text ends in a NUL the buffer's length does not count.
	std::size_t length = size;
	while (length > 0 && static_cast<const char *>(text)[length - 1] == '\0') {
		length--;
	}
	keymap_.reset(xkb_keymap_new_from_buffer(context_.get(), static_cast<const char *>(text), length,
		XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS));
	munmap(text, size);
	state_.reset(keymap_ != nullptr ? xkb_state_new(keymap_.get()) : nullptr);
}

Modifiers Keyboard::active_modifiers() const {
	auto active = [this](const char *name) {
		return xkb_state_mod_name_is_active(state_.get(), name, XKB_STATE_MODS_EFFECTIVE) > 0;
	};
	return {
		.shift = active(XKB_MOD_NAME_SHIFT),
		.ctrl = active(XKB_MOD_NAME_CTRL),
		.alt = active(XKB_MOD_NAME_ALT),
		.logo = active(XKB_MOD_NAME_LOGO),
		.caps_lock = active(XKB_MOD_NAME_CAPS),
		.num_lock = active(XKB_MOD_NAME_NUM),
	};
}

void Keyboard::enter(std::uint32_t serial, wl_surface *surface, const wl_array *keys) {
	seat_.note_serial(serial);
	held_.clear();
	focus_ = SurfaceRoute::of(surface);
	if (focus_ != nullptr) {
		focus_->events().keyboard_enter({static_cast<const std::uint32_t *>(keys->data),
			keys->size / sizeof(std::uint32_t)});
	}
}

void Keyboard::leave(std::uint32_t serial, wl_surface *surface) {
	seat_.note_serial(serial);
	SurfaceRoute *route = SurfaceRoute::of(surface);
	if (route == nullptr || route != focus_) {
		return;
	}
	let_go();
}

// The surface loses the keyboard: by the compositor's leave, or because the surface is gone, which
// the compositor does not tell.
void Keyboard::let_go() {
	std::vector<std::uint32_t> keysyms;
	for (const Held &held : held_) {
		keysyms.push_back(held.keysym);
	}
	SurfaceRoute *route = focus_;
	focus_ = nullptr;
	held_.clear();
	route->events().keyboard_leave(keysyms);
}

void Keyboard::modifiers(std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked,
		std::uint32_t group) {
	if (state_ != nullptr) {
		xkb_state_update_mask(state_.get(), depressed, latched, locked, 0, 0, group);
	}
}

void Keyboard::key(std::uint32_t serial, std::uint32_t code, std::uint32_t state) {
	seat_.note_serial(serial);
	if (focus_ == nullptr || state_ == nullptr) {
		return;
	}
	bool pressed = state == WL_KEYBOARD_KEY_STATE_PRESSED;
	std::uint32_t xkb_code = code + evdev_offset;
	std::uint32_t keysym = xkb_state_key_get_one_sym(state_.get(), xkb_code);
	// A release names the keysym its press did: the modifiers may have changed since.
	auto held = std::ranges::find(held_, code, &Held::code);
	if (held != held_.end()) {
		if (!pressed) {
			keysym = held->keysym;
		}
		held_.erase(held);
	}
	if (pressed) {
		held_.push_back({code, keysym});
	}
	focus_->events().key({
		.code = code,
		.xkb_code = xkb_code,
		.keysym = keysym,
		.pressed = pressed,
		.modifiers = active_modifiers(),
		.state = state_.get(),
		.serial = serial,
	});
}

} // namespace remote::wl
