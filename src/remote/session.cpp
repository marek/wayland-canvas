#include "remote/session.h"

#include <cstdio>
#include <format>

#include "platform/ipc_address.h"
#include "remote/mac/window_list.h"
#include "remote/screen_link.h"
#include "remote/sentences.h"
#include "remote/session_id.h"
#include "remote/window_cut.h"
#include "remote/window_identity.h"

namespace remote {

namespace {

// How long a program gets to end on its own after SIGTERM.
constexpr unsigned grace_ms = 2000;

// How long the screen waits for its density: for the master to come up, and then for the window
// list's first line, which the script prints a second or two after it starts. A Mac that has said
// nothing by then is shown at scale 1 rather than waited for.
constexpr unsigned scale_wait_ms = 5000;

// How long the Mac gets, once the keys and buttons let go at the end are written, to close the
// connection itself. A Mac that does not is left: its Screen Sharing sees the connection drop.
constexpr unsigned link_close_ms = 1000;

} // namespace

Session::Session(Account account, std::string directory, Finished finished)
	: account_(std::move(account)), directory_(std::move(directory)), finished_(std::move(finished)),
	  state_(directory_, account_.id), compositor_ending_(control_socket_path()) {}

void Session::start() {
	state_.connecting();
	showing_ = wants_windows() ? Showing::deciding : Showing::screen;
	if (account_.system != System::macos) {
		end("Windows machines are not supported yet: this session has no RDP client", true);
		return;
	}
	endpoint_ = parse_endpoint(account_.address,
		account_.connection == Connection::direct ? default_port(account_) : 0);
	if (!endpoint_) {
		end(std::format("{} is not a host name or an IP address", account_.address), true);
		return;
	}
	std::expected<std::unique_ptr<wl::Display>, std::string> display = wl::Display::connect(*this);
	if (!display) {
		end(capitalized(display.error()), true);
		return;
	}
	display_ = std::move(*display);
	app_session_ = wl::AppSession::open(*display_, read_session_id(account_.id), *this);
	bridge_ = std::make_unique<ClipboardBridge>(*display_, account_.clipboard);
	keyring_.lookup(account_.id, [this](Password password) { password_found(std::move(password)); });
}

void Session::disconnect() {
	end("Disconnected", false);
}

void Session::password_found(Password password) {
	if (ending_) {
		return;
	}
	if (!password) {
		end(std::string(sentence(password.error())), true);
		return;
	}
	password_ = std::move(*password);
	address_check_.run(account_.address, endpoint_->host, [this](std::string failure) {
		if (ending_) {
			return;
		}
		if (!failure.empty()) {
			end(std::move(failure), true);
			return;
		}
		reach();
	});
}

// Through Remote Login the connection waits for the master to be up, as the tunnel runs over
// it. A direct one opens at once, and asks for the master for the clipboard and for the window
// list, which an account that shows the Mac's windows reads.
void Session::reach() {
	const bool direct = account_.connection == Connection::direct;
	target_ = {
		.user = account_.user,
		.host = endpoint_->host,
		// the address's own port is Screen Sharing's when direct, which is not Remote Login's
		.port = direct ? 0 : endpoint_->port,
		.control_path = control_path(directory_, account_.id),
	};
	// without the master there is no window list, so the screen's scale is final
	const bool master = !direct || account_.clipboard || wants_windows();
	scale_settled_ = !master;
	// the windows are waited for by the window list itself
	if (master && !wants_windows()) {
		scale_timer_.after(scale_wait_ms, [this] { settle_scale(); });
	}
	if (direct) {
		open_connection();
	}
	if (master) {
		master_ = std::make_unique<SshMaster>(children_, target_, *this);
	}
}

void Session::open_connection() {
	rfb::Credentials credentials{account_.user, std::move(password_)};
	password_.clear();
	link_ = std::make_unique<RfbLink>(std::move(credentials), *this, *this,
		[this](TransportEvents &events) {
			return open_screen_sharing(children_, account_.connection, target_, *endpoint_, events);
		});
}

void Session::open_window(const rfb::Framebuffer &screen) {
	const WindowIdentity named = screen_identity(account_.id, account_.name);
	const wl::Identity identity{.title = named.title, .app_id = named.app_id,
		.session = app_session_.get(), .name = named.name};
	window_ = std::make_unique<ScreenWindow>(*display_, identity, screen_scale_, account_.keys, *link_, *this);
	window_->show(screen, {});
	connected_ = true;
	state_.connected(note());
}

// The window list script runs over the master for as long as the windows are shown, and says
// what the screen's scale is with each line.
void Session::open_windows() {
	windows_ = std::make_unique<MacWindows>(children_, *shell_, target_, *display_, app_session_.get(),
		account_.id, *link_, account_.keys, compositor_ending_, *this);
	if (picture_seen_) {
		windows_->picture(link_->screen(), {});
	}
}

// The Mac's density is its main display's, from one line of the window list, read at connect and
// set against the picture when the screen opens.
void Session::read_window_list() {
	scale_timer_.after(scale_wait_ms, [this] { settle_scale(); });
	list_probe_ = std::make_unique<WindowListProbe>(children_, target_,
		[this](WindowListProbe::Outcome outcome) { window_list_read(std::move(outcome)); });
}

// A line that comes after the window opened, or that cannot be read, leaves the scale as it is.
void Session::window_list_read(WindowListProbe::Outcome outcome) {
	if (ending_) {
		return;
	}
	// the probe is deep in its own callback
	probe_timer_.after(0, [this] { list_probe_.reset(); });
	if (!scale_settled_ && outcome.line) {
		if (std::expected<mac::WindowList, mac::Refused> list = mac::parse_window_list(*outcome.line)) {
			probed_list_ = std::move(*list);
		}
	}
	settle_scale();
}

void Session::settle_scale() {
	scale_timer_.cancel();
	scale_settled_ = true;
	show_screen();
}

void Session::set_screen_scale(int scale) {
	if (scale == screen_scale_) {
		return;
	}
	screen_scale_ = scale;
	apply_cursor();
}

void Session::show_screen() {
	const bool shown = showing_ == Showing::screen || showing_ == Showing::locked;
	if (ending_ || !shown || !scale_settled_ || !picture_seen_ || window_ != nullptr) {
		return;
	}
	if (probed_list_) {
		if (const std::expected<int, std::string> scale = picture_scale(*probed_list_, link_->screen()); scale) {
			set_screen_scale(*scale);
		}
		probed_list_.reset();
	}
	open_window(link_->screen());
}

// The call that tells is MacWindows' own, which is destroyed after it.
void Session::fall_back(std::string reason) {
	if (ending_ || showing_ == Showing::screen) {
		return;
	}
	showing_ = Showing::screen;
	screen_reason_ = std::move(reason);
	scale_settled_ = true;
	windows_timer_.after(0, [this] { windows_.reset(); });
	if (window_ == nullptr) {
		show_screen();
		return;
	}
	state_.connected(note());
}

// What the row says while connected, besides that.
std::string Session::note() const {
	std::string text;
	if (!screen_reason_.empty()) {
		text = "The screen is shown as one window: " + screen_reason_;
	}
	if (!clipboard_note_.empty()) {
		text += text.empty() ? clipboard_note_ : ". " + clipboard_note_;
	}
	return text;
}

void Session::end(std::string reason, bool failure) {
	if (ending_) {
		return;
	}
	ending_ = true;
	status_ = failure ? 1 : 0;
	std::fprintf(stderr, "wayland-canvas-remote: %s: %s\n", account_.id.c_str(), reason.c_str());
	state_.ended(reason);
	// the callers are deep in a callback of what is torn down
	teardown_timer_.after(0, [this, reason = std::move(reason), failure] { teardown(reason, failure); });
}

// What the user holds goes up first, and the Mac has it before the connection closes: the windows
// let go of their keys and buttons as they go, the link writes them out and ends politely. Then
// nothing of the session stays: the link, then every program it started.
void Session::teardown(const std::string &reason, bool failure) {
	windows_.reset();
	window_.reset();
	bridge_.reset();
	if (link_ == nullptr) {
		dismantle(reason, failure);
		return;
	}
	const auto dismantled = [this, reason, failure] { dismantle(reason, failure); };
	teardown_timer_.after(link_close_ms, dismantled);
	// the link tells from deep inside its own callback
	link_->finish([this, dismantled] { teardown_timer_.after(0, dismantled); });
}

void Session::dismantle(const std::string &reason, bool failure) {
	link_.reset();
	shell_.reset();
	list_probe_.reset();
	app_session_.reset();
	display_.reset();
	pending_ = failure ? 2 : 1;
	children_.end_all(grace_ms, [this] { part_done(); });
	if (failure) {
		notifier_.send(account_.name, reason, [this] { part_done(); });
	}
}

void Session::part_done() {
	if (--pending_ > 0) {
		return;
	}
	if (master_ != nullptr) {
		master_->remove_control_path();
	}
	finished_(status_);
}

void Session::ready(const rfb::Framebuffer &, std::string_view) {
	screen_ready_ = true;
}

void Session::resized(const rfb::Framebuffer &screen) {
	if (windows_ != nullptr && picture_seen_) {
		windows_->picture(screen, {});
	}
	if (window_ != nullptr) {
		window_->show(screen, {});
	}
}

// The windows are cut from the screen as it changes; the screen's own window is drawn when that
// is what is shown.
void Session::updated(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage) {
	if (ending_) {
		return;
	}
	picture_seen_ = true;
	if (windows_ != nullptr) {
		windows_->picture(screen, damage);
	}
	if (showing_ == Showing::deciding || showing_ == Showing::windows) {
		return;
	}
	if (window_ == nullptr) {
		show_screen();
		return;
	}
	window_->show(screen, damage);
}

// The pointer image is in the screen's pixels as RFB has it, so it is drawn at the density the
// screen is: a Retina Mac's arrow is as small beside its windows as on the Mac. The mask leaves a
// pixel's alpha at 0 or 255 and a hidden pixel at 0, so what comes is already premultiplied.
void Session::cursor(const rfb::Cursor &cursor) {
	cursor_ = cursor;
	apply_cursor();
}

void Session::apply_cursor() {
	if (display_ == nullptr || !cursor_) {
		return;
	}
	display_->set_cursor({.width = cursor_->width, .height = cursor_->height, .hot_x = cursor_->hot_x,
		.hot_y = cursor_->hot_y, .scale = screen_scale_, .argb = cursor_->argb});
}

void Session::cut_text(std::string_view) {
	if (bridge_ != nullptr) {
		bridge_->remote_changed();
	}
}

// There is nothing to ring.
void Session::bell() {}

void Session::failed(std::string reason) {
	end(std::move(reason), true);
}

void Session::connection_lost(std::string reason) {
	end(capitalized(reason), true);
}

// The Mac repeats a key held down by itself.
void Session::repeat_info(int, int) {}

void Session::selection_changed(bool) {}

void Session::selection_lost() {}

// A way to Screen Sharing that never opened says what failed; one that dropped says so.
void Session::link_closed(std::string detail) {
	if (ending_) {
		return;
	}
	if (connected_ || screen_ready_) {
		end(dropped_sentence(account_.address, detail), true);
		return;
	}
	end(link_failure(account_.connection, account_.address, detail), true);
}

void Session::master_ready() {
	if (ending_) {
		return;
	}
	master_up_ = true;
	shell_ = std::make_unique<MacShell>(children_, target_);
	bridge_->set_shell(shell_.get());
	if (!wants_windows()) {
		read_window_list();
	}
	if (account_.connection == Connection::ssh) {
		open_connection();
	}
	if (wants_windows()) {
		open_windows();
	}
}

// Through Remote Login, losing it is losing the Mac. Direct, it is losing the clipboard and the
// window list.
void Session::master_ended(std::string error_text, int exit_status) {
	if (ending_) {
		return;
	}
	const bool was_up = master_up_;
	master_up_ = false;
	bridge_->set_shell(nullptr);
	windows_.reset();
	shell_.reset();
	list_probe_.reset();
	const std::string reason = was_up ? dropped_sentence(account_.address, error_text)
		: ssh_failure(error_text, account_.address, exit_status);
	if (account_.connection == Connection::ssh) {
		end(reason, true);
		return;
	}
	if (showing_ != Showing::screen) {
		fall_back(std::format("no window list{}: {}", account_.clipboard ? " and no clipboard" : "", reason));
		return;
	}
	if (account_.clipboard) {
		clipboard_note_ = "No clipboard: " + reason;
	}
	settle_scale();
	if (connected_) {
		state_.connected(note());
	}
}

void Session::screen_closed() {
	end("The window was closed", false);
}

void Session::screen_keyboard_entered() {
	bridge_->keyboard_entered();
}

void Session::screen_keyboard_left() {
	bridge_->keyboard_left();
}

void Session::session_created(std::string_view id) {
	if (!write_session_id(account_.id, id)) {
		std::fprintf(stderr, "wayland-canvas-remote: %s: cannot keep the session id in %s\n",
			account_.id.c_str(), session_id_path(account_.id).c_str());
	}
}

void Session::windows_scale(int scale) {
	set_screen_scale(scale);
	scale_settled_ = true;
}

// The screen's window, when there is one, goes with the Mac's windows coming.
void Session::windows_shown() {
	if (ending_) {
		return;
	}
	showing_ = Showing::windows;
	window_.reset();
	connected_ = true;
	state_.connected(note());
}

void Session::windows_locked() {
	if (ending_) {
		return;
	}
	showing_ = Showing::locked;
	show_screen();
}

// What the window list gave up on is partly the Mac's own words, as the last line its command's ssh
// printed.
void Session::windows_lost(std::string why) {
	fall_back(bounded_line(why, max_sentence_bytes));
}

// The notification does not wait for anything: there is nothing to do when it is shown.
void Session::close_refused(std::string sentence) {
	if (ending_) {
		return;
	}
	notifier_.send(account_.name, std::move(sentence), [] {});
}

// A log out is the user's own end of the session; the Mac's windows stay as they are.
void Session::windows_ending() {
	disconnect();
}

void Session::remote_keyboard_entered() {
	bridge_->keyboard_entered();
}

void Session::remote_keyboard_left() {
	bridge_->keyboard_left();
}

} // namespace remote
