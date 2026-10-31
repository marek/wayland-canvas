#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "remote/key_mapper.h"
#include "remote/pointer_mapper.h"
#include "remote/remote_input.h"
#include "remote/rfb/client.h"
#include "remote/wayland/display.h"
#include "remote/wayland/window.h"

namespace remote {

class ScreenEvents {
public:
	virtual ~ScreenEvents() = default;
	// The user closed the window.
	virtual void screen_closed() = 0;
	virtual void screen_keyboard_entered() = 0;
	virtual void screen_keyboard_left() = 0;
};

// The Mac's screen as one window, with the compositor's title bar: the screen scaled to the window
// keeping its shape, and the window's pointer and keys sent to the Mac as the pointer and keys of
// its screen. It opens as a window and then goes fullscreen, which is how the compositor gives a
// window that was open on a desktop with others a desktop of its own.
class ScreenWindow : public wl::WindowEvents {
public:
	ScreenWindow(wl::Display &display, const wl::Identity &identity, Keys keys, RemoteInput &input,
		ScreenEvents &events);

	// Shows the screen; `damage` is what changed since the last call, empty for all of it.
	void show(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage);

	void pointer_enter(wl::Point at) override;
	void pointer_leave() override;
	void pointer_motion(wl::Point at) override;
	void pointer_button(std::uint32_t button, bool pressed, std::uint32_t serial) override;
	void scroll(wl::Axis axis, int steps) override;
	void keyboard_enter() override;
	void keyboard_leave(std::span<const std::uint32_t> held) override;
	void key(const wl::Key &key) override;
	void configure(const wl::Configure &configure) override;
	void close() override;

private:
	PointerView view() const;
	void send_pointer(const RemotePointer &pointer) { input_.pointer(pointer); }

	RemoteInput &input_;
	ScreenEvents &events_;
	KeyMapper key_mapper_;
	PointerMapper pointer_mapper_;
	wl::Window window_;
	std::vector<wl::Rect> damage_;
	int screen_width_ = 0, screen_height_ = 0;
	bool asked_fullscreen_ = false;
};

} // namespace remote
