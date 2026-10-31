#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "remote/children.h"
#include "remote/ending_probe.h"
#include "remote/glib_async.h"
#include "remote/input_hold.h"
#include "remote/key_mapper.h"
#include "remote/line_command.h"
#include "remote/mac/app_icons.h"
#include "remote/mac/classification.h"
#include "remote/mac/window_list.h"
#include "remote/mac_commands.h"
#include "remote/mac_popups.h"
#include "remote/mac_shell.h"
#include "remote/off_screen_windows.h"
#include "remote/pointer_mapper.h"
#include "remote/remote_window.h"
#include "remote/rfb/client.h"
#include "remote/rfb_link.h"
#include "remote/ssh_command.h"
#include "remote/timer_hold_clock.h"
#include "remote/timer_restore_clock.h"
#include "remote/wayland/app_session.h"
#include "remote/wayland/display.h"
#include "remote/window_cut.h"
#include "remote/window_identity.h"

namespace remote {

class MacWindowsEvents : public RemoteWindowEvents {
public:
	// The buffer scale the screen is drawn at (`picture_scale`), from each list the screen has
	// been read against: the density the screen as one window is drawn at.
	virtual void windows_scale(int scale) = 0;
	// The Mac is unlocked and its windows are about to open here. Told before the first of
	// them opens, and again after each time the Mac was locked.
	virtual void windows_shown() = 0;
	// The Mac is locked, or at its login window, and every window here is closed.
	virtual void windows_locked() = 0;
	// The window list is over for good: `why` is a clause for the row. Every window here is
	// closed and nothing more is told; the caller destroys the object, not inside this call.
	virtual void windows_lost(std::string why) = 0;
	// The Mac did not close a window the user closed here; `sentence` says which and why, for the user.
	virtual void close_refused(std::string sentence) = 0;
	// The compositor says its session is ending and asked a window to close: a log out, which
	// leaves the Mac's windows open. Nothing more is told; the caller destroys the object, not
	// inside this call.
	virtual void windows_ending() = 0;
};

// A Mac's windows one by one (docs/intents/apps/remote-desktops.md, Windows one by one): the
// window-list script run over the session's ssh connection for as long as this object lives,
// each of its lines read, classified and applied to the windows here. A window opens for each
// Mac window and for the menu bar, shows what the Mac's screen shows of it, is retitled and
// resized as the Mac does, and closes with it. The windows wait for the first picture of the
// screen; an unlocked Mac's windows are the only ones here.
//
// Their input goes to the Mac through one pointer and one hold: a press or a key for a window
// that is not in front on the Mac asks the Mac to raise it, and waits for the list to show it.
// Closing a window here closes it on the Mac, unless the compositor says its session is ending,
// and a size the compositor gives it sizes it there; the window changes only as the list says. A
// window the Mac takes off its screen is minimized here with the last picture it had, and one the
// user restores here is brought back on the Mac.
class MacWindows : public LineCommandEvents, public FrontOfMac, public MacCommandsEvents,
		public RemoteWindowRequests, public OffScreenEvents {
public:
	// `link` gives the screen and takes the windows' input; `shell` runs the Mac's commands and
	// must outlive this object. Each window is named in `app_session`, which must outlive the
	// windows, so a restore at login places it; null when the compositor offers none.
	MacWindows(Children &children, MacShell &shell, const SshTarget &target, wl::Display &display,
		wl::AppSession *app_session, std::string account_id, RfbLink &link, Keys keys,
		EndingProbe &ending, MacWindowsEvents &events);
	// Closes every popup and window, so what the user holds on them is let go (release_surfaces).
	~MacWindows();
	MacWindows(const MacWindows &) = delete;
	MacWindows &operator=(const MacWindows &) = delete;

	// The screen changed by `damage`; the first call is the first picture, and an empty
	// `damage` says only that the screen has a new size.
	void picture(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage);

	// The window of the Mac's window `id`; null when none is open.
	RemoteWindow *window(std::int64_t id) const;

private:
	// What the Mac says of a window that has one here.
	struct Entry {
		std::int64_t id = 0;
		int pid = 0;
		WindowIdentity identity;
		mac::AppRef app;
		bool menu_bar = false;
		// The Mac has it off its screen: minimized, its app hidden, or on another Space
		bool hidden = false;
	};

	// The size a window's resize waits for, and whether one is on its way
	struct Resize {
		bool in_flight = false;
		std::optional<wl::Size> pending;
	};

	enum class Verdict { none, windows, locked };

	void line(std::string text) override;
	void ended(std::string error_text, int exit_status) override;
	// The first window the classification keeps: the one in front of the Mac's other windows.
	bool in_front(std::int64_t window) const override;
	void raise(std::int64_t window) override;
	void raise_answered(std::int64_t window, bool worked) override;
	void close_answered(std::int64_t window, const mac::Reply &reply) override;
	void resize_answered(std::int64_t window, const mac::Reply &reply) override;
	// Closes the window on the Mac, and keeps it here until the list drops it, unless the compositor
	// says its session is ending: then the session disconnects and the Mac's window stays open.
	// The menu bar is not closed, and a window already being closed is not closed again.
	void close_requested(std::int64_t window) override;
	// Resizes the window on the Mac: one request in flight per window, and the latest one waits.
	void resize_requested(std::int64_t window, int width, int height) override;
	void activation_told(std::int64_t window, bool activated) override;
	void minimize(std::int64_t window) override;
	void show_again(std::int64_t window) override;
	void restore_on_mac(std::int64_t window) override;
	void lose(std::string why);
	// Closes the popups, top down, and the windows, and sends what the hold kept back.
	void release_surfaces();
	std::vector<Entry> entries_of(const mac::WindowList &list, const mac::Classification &classes) const;
	// Applies the latest list to the screen as it is.
	void apply();
	void show(std::span<const WindowChange> changes);
	// Closes the windows the Mac no longer has.
	void prune();
	// Tells the off-screen windows which open windows the Mac has off its screen.
	void tell_off_screen();
	RemoteWindow &window_of(const Entry &entry);
	void ask_for_icon(const Entry &entry);
	// Presses the close button of the window on the Mac.
	void close_on_mac(std::int64_t window);

	std::string account_id_;
	wl::Display &display_;
	wl::AppSession *app_session_;
	RfbLink &link_;
	Keys keys_;
	EndingProbe &ending_;
	MacWindowsEvents &events_;
	mac::AppIcons icons_;
	WindowCut cut_;
	std::optional<mac::WindowList> list_;
	mac::Classification classes_;
	std::vector<Entry> wanted_;
	// The one pointer the Mac has, shared by its windows
	PointerMapper pointer_;
	TimerHoldClock clock_;
	InputHold hold_;
	// Each restoring window's second
	TimerRestoreClock restore_clock_;
	OffScreenWindows off_screen_;
	MacCommands commands_;
	// Tells the hold that the raise of a window that is gone failed, off the call that asked
	Timer gone_;
	// The sizes asked of the Mac for the windows that have one in flight or waiting
	std::map<std::int64_t, Resize> resizes_;
	// After the members they read, so they are closed first
	std::map<std::int64_t, std::unique_ptr<RemoteWindow>> windows_;
	// After the windows they hang on, so they are closed first
	MacPopups popups_;
	Verdict verdict_ = Verdict::none;
	bool picture_seen_ = false;
	bool lost_ = false;
	// How long the script has to print its first line
	Timer deadline_;
	std::unique_ptr<LineCommand> command_;
	// The windows with a close under way, asked of the compositor's socket or of the Mac and not
	// answered yet: a second close of one waits for the first's answer
	std::set<std::int64_t> closing_;
	// Ends the answers of the probe once this object is gone
	Lifetime life_;
};

} // namespace remote
