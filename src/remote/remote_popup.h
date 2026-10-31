#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "remote/input_hold.h"
#include "remote/key_mapper.h"
#include "remote/pointer_mapper.h"
#include "remote/popup_place.h"
#include "remote/remote_window.h"
#include "remote/surface_input.h"
#include "remote/wayland/popup.h"
#include "remote/window_cut.h"

namespace remote {

class RemotePopupEvents {
public:
	virtual ~RemotePopupEvents() = default;
	// The compositor placed popup `id`: what waits for it can open.
	virtual void popup_placed(std::int64_t id) = 0;
	// The compositor ended popup `id`. Not to be destroyed inside this call.
	virtual void popup_dismissed(std::int64_t id) = 0;
};

// What a remote popup's input goes through: the one pointer the Mac has, the account's keys, the hold
// the input passes, which a popup never makes wait for a raise, and where the keyboard it gets and
// loses is told.
struct RemotePopupInput {
	InputHold &hold;
	PointerMapper &pointer;
	Keys keys;
	RemoteWindowEvents &keyboard;
};

struct RemotePopupSetup {
	wl::Display &display;
	// The Mac's window id of the popup.
	std::int64_t id;
	PopupPlace place;
	// The picture it opens with, of the size and scale `place` says.
	const WindowImage &image;
	// The serial of the press that opened it, which it grabs with; 0 takes no grab.
	std::uint32_t grab_serial;
	const WindowCut &cut;
	const RemotePopupInput &input;
	RemotePopupEvents &events;
};

// A menu or a tooltip of the Mac as an xdg popup of a window or of another popup (docs/intents/apps/remote-desktops.md,
// Windows one by one): the picture cut from the Mac's screen, at the place the Mac put it. Its pointer,
// scroll and keys go to the Mac through `SurfaceInput` at the pixels of the Mac's screen the picture
// shows, with no raise: a popup is the window of the press that opened it. What the setup names
// outlives the popup.
class RemotePopup : public wl::PopupEvents {
public:
	RemotePopup(const RemotePopupSetup &setup, const wl::Window &parent);
	RemotePopup(const RemotePopupSetup &setup, const RemotePopup &parent);

	std::int64_t id() const { return id_; }
	const PopupPlace &place() const { return place_; }
	// Where the picture lies in the popup: empty until the compositor has placed the popup.
	const wl::Layout &layout() const { return popup_->layout(); }
	bool mapped() const { return popup_->layout().content.width > 0; }

	// Shows what `change` says changed in `image`.
	void show(const WindowImage &image, const WindowChange &change);

	void pointer_enter(wl::Point at) override;
	void pointer_leave() override;
	void pointer_motion(wl::Point at) override;
	void pointer_button(std::uint32_t button, bool pressed, std::uint32_t) override;
	void scroll(wl::Axis axis, int steps) override;
	void keyboard_enter() override { keyboard_.remote_keyboard_entered(); }
	void keyboard_leave(std::span<const std::uint32_t> held) override;
	void key(const wl::Key &key) override;
	void configure(wl::Rect) override { events_.popup_placed(id_); }
	void done() override { events_.popup_dismissed(id_); }

private:
	explicit RemotePopup(const RemotePopupSetup &setup);

	PointerView view() const;

	std::int64_t id_;
	PopupPlace place_;
	const WindowCut &cut_;
	RemoteWindowEvents &keyboard_;
	RemotePopupEvents &events_;
	std::vector<wl::Rect> damage_;
	HeldInput held_;
	SurfaceInput input_;
	// Last, so the surface is gone before what its events reach
	std::unique_ptr<wl::Popup> popup_;
};

} // namespace remote
