#include "remote/session.h"

#include <cstdio>
#include <format>

#include "remote/screen_link.h"
#include "remote/sentences.h"
#include "remote/session_id.h"

namespace remote {

namespace {

// How long a program gets to end on its own after SIGTERM.
constexpr unsigned grace_ms = 2000;

// What the screen window is called in the account's session, which a restore places it by.
constexpr std::string_view screen_name = "screen";

} // namespace

Session::Session(Account account, std::string directory, Finished finished)
	: account_(std::move(account)), directory_(std::move(directory)), finished_(std::move(finished)),
	  state_(directory_, account_.id) {}

void Session::start() {
	state_.connecting();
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
// it. A direct one opens at once, and asks for the master only for the clipboard.
void Session::reach() {
	const bool direct = account_.connection == Connection::direct;
	target_ = {
		.user = account_.user,
		.host = endpoint_->host,
		// the address's own port is Screen Sharing's when direct, which is not Remote Login's
		.port = direct ? 0 : endpoint_->port,
		.control_path = control_path(directory_, account_.id),
	};
	if (direct) {
		open_connection();
	}
	if (!direct || account_.clipboard) {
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
	const std::string app_id = std::format("wayland-canvas-remote.{}", account_.id);
	const wl::Identity identity{.title = account_.name, .app_id = app_id,
		.session = app_session_.get(), .name = screen_name};
	window_ = std::make_unique<ScreenWindow>(*display_, identity, account_.keys, *link_, *this);
	window_->show(screen, {});
	connected_ = true;
	state_.connected(note());
}

// What the row says while connected, besides that.
std::string Session::note() const {
	std::string text;
	if (account_.windows == WindowMode::one_by_one) {
		text = "The screen is shown as one window: the window list is not read";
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

// Nothing of the session stays: the window, the link, then every program it started.
void Session::teardown(const std::string &reason, bool failure) {
	window_.reset();
	bridge_.reset();
	link_.reset();
	shell_.reset();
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
	if (window_ != nullptr) {
		window_->show(screen, {});
	}
}

void Session::updated(const rfb::Framebuffer &screen, std::span<const rfb::Rect> damage) {
	if (ending_) {
		return;
	}
	if (window_ == nullptr) {
		open_window(screen);
		return;
	}
	window_->show(screen, damage);
}

// The mask leaves a pixel's alpha at 0 or 255 and a hidden pixel at 0, so what comes is already
// premultiplied.
void Session::cursor(const rfb::Cursor &cursor) {
	if (display_ == nullptr) {
		return;
	}
	display_->set_cursor({.width = cursor.width, .height = cursor.height, .hot_x = cursor.hot_x,
		.hot_y = cursor.hot_y, .scale = 1, .argb = cursor.argb});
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
	if (account_.connection == Connection::ssh) {
		open_connection();
	}
}

// Through Remote Login, losing it is losing the Mac. Direct, it is losing the clipboard.
void Session::master_ended(std::string error_text, int exit_status) {
	if (ending_) {
		return;
	}
	const bool was_up = master_up_;
	master_up_ = false;
	bridge_->set_shell(nullptr);
	shell_.reset();
	const std::string reason = was_up ? dropped_sentence(account_.address, error_text)
		: ssh_failure(error_text, account_.address, exit_status);
	if (account_.connection == Connection::ssh) {
		end(reason, true);
		return;
	}
	clipboard_note_ = "No clipboard: " + reason;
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

} // namespace remote
