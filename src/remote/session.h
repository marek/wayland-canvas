#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "remote/account.h"
#include "remote/address_check.h"
#include "remote/children.h"
#include "remote/clipboard_bridge.h"
#include "remote/ending_probe.h"
#include "remote/glib_async.h"
#include "remote/keyring.h"
#include "remote/mac_shell.h"
#include "remote/mac_windows.h"
#include "remote/notifier.h"
#include "remote/rfb/client.h"
#include "remote/rfb_link.h"
#include "remote/screen_window.h"
#include "remote/ssh_command.h"
#include "remote/ssh_master.h"
#include "remote/state_reporter.h"
#include "remote/wayland/app_session.h"
#include "remote/wayland/display.h"
#include "remote/window_list_probe.h"

namespace remote {

// One account's session with a Mac (docs/intents/apps/remote-desktops.md, A session): the Mac's
// screen as one window on the canvas, or its windows one by one, from the password in the keyring
// to the Mac's answer, until the session ends and says why in its state file and, when it failed,
// in a notification. The caller holds the account's lock for the session's life. Each window is
// named in the account's session of xdg-session-management-v1, whose id is kept between runs
// (session_id.h), so a restore at login places it.
class Session : public rfb::Events, public wl::DisplayEvents, public RfbLinkEvents,
		public SshMasterEvents, public ScreenEvents, public MacWindowsEvents,
		public wl::AppSessionEvents {
public:
	// Called once, from the main loop, when the session is over and nothing of it is left:
	// 0 for an end the user chose, 1 for a failure.
	using Finished = std::function<void(int status)>;

	// `directory` is the runtime directory the state file, the lock and the ssh control socket live in.
	Session(Account account, std::string directory, Finished finished);
	Session(const Session &) = delete;
	Session &operator=(const Session &) = delete;

	void start();
	// The user's Disconnect.
	void disconnect();

private:
	void password_found(Password password);
	void reach();
	void open_connection();
	void open_window(const rfb::Framebuffer &screen);
	bool wants_windows() const { return account_.windows == WindowMode::one_by_one; }
	void open_windows();
	void read_window_list();
	void window_list_read(WindowListProbe::Outcome outcome);
	// The screen shows as one window for good, the account's windows being out of reach for the
	// reason given, a clause for the row: the windows are closed and not tried again.
	void fall_back(std::string reason);
	// Opens the screen's window when the screen is what the session shows, its picture is there
	// and its scale is final.
	void show_screen();
	// The screen's scale is final: the window list gave it, will not, or took too long.
	void settle_scale();
	// The screen's scale as `picture_scale` gave it; the Mac's pointer image is at that density.
	void set_screen_scale(int scale);
	// Gives the compositor the Mac's pointer image, at the screen's scale.
	void apply_cursor();
	void end(std::string reason, bool failure);
	void teardown(const std::string &reason, bool failure);
	// The rest of the teardown, once the link has written what the windows let go of.
	void dismantle(const std::string &reason, bool failure);
	void part_done();
	std::string note() const;

	void ready(const rfb::Framebuffer &screen, std::string_view name) override;
	void resized(const rfb::Framebuffer &screen) override;
	void updated(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage) override;
	void cursor(const rfb::Cursor &cursor) override;
	void cut_text(std::string_view text) override;
	void bell() override;
	void failed(std::string reason) override;

	void connection_lost(std::string reason) override;
	void repeat_info(int rate, int delay_ms) override;
	void selection_changed(bool offers_text) override;
	void selection_lost() override;

	void link_closed(std::string detail) override;

	void master_ready() override;
	void master_ended(std::string error_text, int exit_status) override;

	void screen_closed() override;
	void screen_keyboard_entered() override;
	void screen_keyboard_left() override;

	void session_created(std::string_view id) override;
	void windows_scale(int scale) override;
	void windows_shown() override;
	void windows_locked() override;
	void windows_lost(std::string why) override;
	void close_refused(std::string sentence) override;
	void windows_ending() override;
	void remote_keyboard_entered() override;
	void remote_keyboard_left() override;

	Account account_;
	std::string directory_;
	Finished finished_;
	StateReporter state_;
	// Every other member that starts a program or holds a reference to Children goes after it,
	// so they are gone before it is.
	Children children_;
	Notifier notifier_;
	// Asked by the Mac's windows whether a close is the compositor ending its session
	EndingProbe compositor_ending_;
	Keyring keyring_;
	AddressCheck address_check_;
	std::optional<Endpoint> endpoint_;
	SshTarget target_;
	std::string password_;
	std::unique_ptr<wl::Display> display_;
	std::unique_ptr<wl::AppSession> app_session_; // null when the compositor offers none
	std::unique_ptr<ClipboardBridge> bridge_;
	std::unique_ptr<SshMaster> master_;
	std::unique_ptr<MacShell> shell_;
	std::unique_ptr<WindowListProbe> list_probe_;
	std::unique_ptr<RfbLink> link_;
	std::unique_ptr<ScreenWindow> window_;
	std::unique_ptr<MacWindows> windows_;
	// What the session shows: nothing yet while the window list is waited for to say which, the
	// Mac's windows, the screen as one window while the Mac is locked and its windows come back
	// after, or the screen as one window for good
	enum class Showing { deciding, windows, locked, screen };
	Showing showing_ = Showing::screen;
	// Why the screen is one window though the account asks for its windows: what the row says
	std::string screen_reason_;
	// What the row says while connected, besides that: why there is no clipboard
	std::string clipboard_note_;
	// The buffer scale of the screen's window: `picture_scale` of the window list the session read
	// before the window opened, else 1
	int screen_scale_ = 1;
	// The Mac's latest pointer image, in the screen's pixels
	std::optional<rfb::Cursor> cursor_;
	// The list the probe read at connect, kept until the window opens and the picture can say
	// its scale
	std::optional<mac::WindowList> probed_list_;
	bool scale_settled_ = false;
	// The Mac has drawn a picture, which waits for the scale
	bool picture_seen_ = false;
	bool master_up_ = false;
	bool screen_ready_ = false;
	bool connected_ = false;
	bool ending_ = false;
	int pending_ = 0;
	int status_ = 0;
	Timer teardown_timer_;
	// How long the window waits for the window list's line
	Timer scale_timer_;
	// Destroys the probe once its callback is over
	Timer probe_timer_;
	// Destroys the windows once the call that told they are lost is over
	Timer windows_timer_;
};

} // namespace remote
