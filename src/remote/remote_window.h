#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "remote/input_hold.h"
#include "remote/key_mapper.h"
#include "remote/pointer_mapper.h"
#include "remote/surface_input.h"
#include "remote/wayland/window.h"
#include "remote/window_cut.h"

namespace remote {

class RemoteWindowEvents {
public:
	virtual ~RemoteWindowEvents() = default;
	virtual void remote_keyboard_entered() = 0;
	virtual void remote_keyboard_left() = 0;
};

// What the user does to a window on the canvas that is asked of the Mac, and what the compositor
// says of its focus.
class RemoteWindowRequests {
public:
	virtual ~RemoteWindowRequests() = default;
	// The user closed the window.
	virtual void close_requested(std::int64_t window) = 0;
	// The compositor sized the window to `width` x `height` logical pixels, other than the
	// picture's: the points the Mac's window is to be.
	virtual void resize_requested(std::int64_t window, int width, int height) = 0;
	// Every configure of the window says whether it is the activated one.
	virtual void activation_told(std::int64_t window, bool activated) = 0;
};

// What a remote window's input goes through: the one pointer the Mac has, the account's keys, the
// hold that waits for a raise, and where the user's closing and sizing of the window are asked of the Mac.
struct RemoteWindowInput {
	InputHold &hold;
	PointerMapper &pointer;
	Keys keys;
	RemoteWindowRequests &requests;
	// A press or a key brings the window to the front first. Not the menu bar's, which is no window of an app.
	bool raises = true;
};

// One of the Mac's windows, or its menu bar, as a window on the canvas (docs/intents/apps/remote-desktops.md,
// Windows one by one): the picture cut from the Mac's screen, with the frame the Mac drew, and the
// id the Mac gives it. The window takes the size of its picture; a window the compositor sizes
// otherwise shows the picture scaled to fit. Its pointer, scroll and keys go to the Mac through
// `SurfaceInput`, at the pixels of the Mac's screen the picture shows, and through the hold that
// raises the window first; the keyboard it gets and loses is told to `events`.
class RemoteWindow : public wl::WindowEvents {
public:
	// `cut` holds the picture and where it lies on the Mac's screen, read at each event; it must
	// outlive the window.
	// `identity` is given before the window's first commit, which is when a restore at login
	// places a window by its name.
	RemoteWindow(wl::Display &display, std::int64_t id, int pid, const wl::Identity &identity,
		const WindowCut &cut, const RemoteWindowInput &input, RemoteWindowEvents &events);

	// The Mac's id of the window; the menu bar's own id for the menu bar.
	std::int64_t id() const { return id_; }
	// The process of the app that owns it.
	int pid() const { return pid_; }
	const wl::Window &window() const { return window_; }

	void retitle(std::string_view title);
	// The Mac did not take the size asked of it: the window is the picture's size again.
	void use_mac_size();
	// Sets the window's icon; false when the compositor offers no window icons.
	bool set_icon(std::span<const wl::Icon> icons) { return window_.set_icon(icons); }
	// Minimizes the window here, as the Mac has its window off its screen.
	void minimize() { window_.set_minimized(); }
	// Asks the compositor to show the window again, citing the serial of an input event it gave us.
	void activate(std::uint32_t serial) { window_.activate(serial); }
	// Shows what `change` says changed in `image`. A new picture, or one at another size or
	// scale, takes the window to the picture's size.
	void show(const WindowImage &image, const WindowChange &change);

	void pointer_enter(wl::Point at) override;
	void pointer_leave() override;
	void pointer_motion(wl::Point at) override;
	void pointer_button(std::uint32_t button, bool pressed, std::uint32_t) override;
	void scroll(wl::Axis axis, int steps) override;
	void keyboard_enter() override { events_.remote_keyboard_entered(); }
	void keyboard_leave(std::span<const std::uint32_t> held) override;
	void key(const wl::Key &key) override;
	void configure(const wl::Configure &configure) override;
	void close() override { requests_.close_requested(id_); }

private:
	// Where the picture lies in the window, and which pixels of the Mac's screen it shows now.
	// Empty content while the window has no picture or the cut has none of it.
	PointerView view() const;

	std::int64_t id_;
	int pid_;
	const WindowCut &cut_;
	RemoteWindowRequests &requests_;
	RemoteWindowEvents &events_;
	std::string title_;
	// The size of the compositor's latest configure, 0 where it left the choice to the window
	wl::Size compositor_size_;
	std::vector<wl::Rect> damage_;
	int width_ = 0, height_ = 0, scale_ = 0;
	HeldInput held_;
	SurfaceInput input_;
	wl::Window window_;
};

} // namespace remote
