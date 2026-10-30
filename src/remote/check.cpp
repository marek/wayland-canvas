#include "remote/check.h"

#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <format>

#include "remote/mac/classification.h"
#include "remote/mac/scripts.h"
#include "remote/screen_link.h"
#include "remote/sentences.h"

namespace remote {

namespace {

// How long a program gets to end on its own after SIGTERM.
constexpr unsigned grace_ms = 2000;
// What asks the Mac for its version.
constexpr const char *version_command = "sw_vers -productVersion";

// Why a window-list script that printed no line has none.
std::string why_no_list(const WindowListProbe::Outcome &outcome) {
	if (!outcome.error_text.empty()) {
		return outcome.error_text;
	}
	if (outcome.exit_status > 0) {
		return std::format("ssh ended with status {}", outcome.exit_status);
	}
	return "the script ended without printing a list";
}

} // namespace

Check::Check(Account account, std::string directory, Finished finished)
	: account_(std::move(account)), directory_(std::move(directory)), finished_(std::move(finished)) {}

void Check::start() {
	if (account_.system != System::macos) {
		emit(windows_machine());
		finish();
		return;
	}
	const bool direct = account_.connection == Connection::direct;
	endpoint_ = parse_endpoint(account_.address, direct ? default_port(account_) : 0);
	if (!endpoint_) {
		emit(address_malformed(account_.address));
		skip_from(MacPart::login, MacPart::address);
		return;
	}
	target_ = {
		.user = account_.user,
		.host = endpoint_->host,
		// the address's own port is Screen Sharing's when direct, which is not Remote Login's
		.port = direct ? 0 : endpoint_->port,
		// a name of its own: a session of the account keeps the socket it made
		.control_path = control_path(directory_, std::format("{}:check:{}", account_.id, getpid())),
	};
	check_address();
}

void Check::abort() {
	if (ending_) {
		return;
	}
	ending_ = true;
	passed_all_ = false;
	step_.after(0, [this] { teardown(); });
}

// Whether the machine is the Mac, and whether anything answers where the connection goes.
void Check::check_address() {
	address_check_.run(account_.address, endpoint_->host, [this](std::string failure) {
		address_answered(std::move(failure));
	});
}

void Check::address_answered(std::string failure) {
	if (ending_) {
		return;
	}
	if (!failure.empty()) {
		emit(address_refused(failure));
		skip_from(MacPart::login, MacPart::address);
		return;
	}
	const int port = endpoint_->port != 0 ? endpoint_->port : default_port(account_);
	port_probe_.run({endpoint_->host, port}, [this, port](std::string why) {
		port_answered(port, std::move(why));
	});
}

void Check::port_answered(int port, std::string failure) {
	if (ending_) {
		return;
	}
	if (!failure.empty()) {
		emit(address_silent(access(), port, failure));
		skip_from(MacPart::login, MacPart::address);
		return;
	}
	emit(address_answers(endpoint_->host, port));
	keyring_.lookup(account_.id, [this](Password password) { password_found(std::move(password)); });
}

// Through Remote Login the login waits for the master, as the tunnel runs over it; a direct
// account logs in at once and asks for the master after.
void Check::password_found(Password password) {
	if (ending_) {
		return;
	}
	password_ = std::move(password);
	if (account_.connection == Connection::direct) {
		check_login();
		return;
	}
	open_master();
}

void Check::open_master() {
	master_ = std::make_unique<SshMaster>(children_, target_, *this);
}

void Check::master_ready() {
	if (ending_) {
		return;
	}
	master_up_ = true;
	shell_ = std::make_unique<MacShell>(children_, target_);
	if (account_.connection == Connection::direct) {
		check_remote_login();
		return;
	}
	check_login();
}

// A master that was up and goes leaves the commands to fail each on its own.
void Check::master_ended(std::string error_text, int exit_status) {
	if (ending_) {
		return;
	}
	if (master_up_) {
		master_up_ = false;
		return;
	}
	if (account_.connection == Connection::ssh) {
		// the tunnel never had a connection to run over
		emit(password_ ? not_checked(MacPart::login, MacPart::remote_login)
			: login_keyring(password_.error(), account_.user));
	}
	emit(remote_login_refused(access(), ssh_failure(error_text, account_.address, exit_status)));
	skip_from(MacPart::window_list, MacPart::remote_login);
}

void Check::check_login() {
	if (!password_) {
		emit(login_keyring(password_.error(), account_.user));
		after_login();
		return;
	}
	rfb::Credentials credentials{account_.user, std::move(*password_)};
	login_ = std::make_unique<LoginProbe>(std::move(credentials), account_.connection, account_.address,
		[this](TransportEvents &events) {
			return open_screen_sharing(children_, account_.connection, target_, *endpoint_, events);
		},
		[this](std::string failure) { login_answered(std::move(failure)); });
}

void Check::login_answered(std::string failure) {
	if (ending_) {
		return;
	}
	emit(failure.empty() ? login_accepted(account_.user) : login_failed(account_.user, failure));
	then([this] {
		login_.reset();
		after_login();
	});
}

void Check::after_login() {
	if (account_.connection == Connection::direct) {
		open_master();
		return;
	}
	check_remote_login();
}

void Check::check_remote_login() {
	shell_->run(version_command, {}, [this](std::optional<std::string> output) {
		if (ending_) {
			return;
		}
		if (!output) {
			emit(remote_login_no_command(access()));
			skip_from(MacPart::window_list, MacPart::remote_login);
			return;
		}
		emit(remote_login_answers(last_line(*output)));
		check_window_list();
	});
}

void Check::check_window_list() {
	list_probe_ = std::make_unique<WindowListProbe>(children_, target_,
		[this](WindowListProbe::Outcome outcome) {
			if (ending_) {
				return;
			}
			then([this, outcome = std::move(outcome)] {
				list_probe_.reset();
				window_list_read(outcome);
			});
		});
}

void Check::window_list_read(const WindowListProbe::Outcome &outcome) {
	if (!outcome.line) {
		emit(window_list_refused(access(), why_no_list(outcome)));
		skip_from(MacPart::titles, MacPart::window_list);
		return;
	}
	const std::expected<mac::WindowList, mac::Refused> list = mac::parse_window_list(*outcome.line);
	if (!list) {
		emit(window_list_unreadable(list.error().reason));
		skip_from(MacPart::titles, MacPart::window_list);
		return;
	}
	if (list->locked) {
		emit(window_list_locked());
		skip_from(MacPart::titles, MacPart::window_list);
		return;
	}
	for (const std::size_t index : mac::classify(*list).windows) {
		windows_.push_back(list->windows[index]);
	}
	emit(window_list_found(static_cast<int>(list->windows.size()), static_cast<int>(windows_.size())));
	check_titles();
}

void Check::check_titles() {
	if (windows_.empty()) {
		emit(titles_no_window());
		emit(not_checked(MacPart::raise, "no window to bring to the front"));
		finish();
		return;
	}
	const int titled = static_cast<int>(std::ranges::count_if(windows_,
		[](const mac::Window &window) { return !window.title.empty(); }));
	const int windows = static_cast<int>(windows_.size());
	emit(titled > 0 ? titles_found(titled, windows) : titles_missing(windows));
	check_raise();
}

// The frontmost window, which is already in front, so nothing on the Mac changes.
void Check::check_raise() {
	const mac::Window &front = windows_.front();
	const mac::Command command = mac::raise_command(front.pid, front.id);
	const std::string window = window_words(front.app, front.title);
	shell_->run(command.line, command.input, [this, window](std::optional<std::string> output) {
		if (ending_) {
			return;
		}
		if (!output) {
			emit(raise_no_command(access(), window));
		} else {
			const mac::Reply reply = mac::parse_reply(last_line(*output));
			emit(reply.ok ? raise_done(window) : raise_refused(window, reply.reason));
		}
		finish();
	});
}

void Check::emit(const CheckPart &part) {
	if (!part.ok) {
		passed_all_ = false;
	}
	std::fprintf(stdout, "%s\n", part_line(part).c_str());
	std::fflush(stdout);
}

void Check::skip_from(MacPart first, MacPart needs) {
	for (int part = static_cast<int>(first); part <= static_cast<int>(MacPart::raise); part++) {
		emit(not_checked(static_cast<MacPart>(part), needs));
	}
	finish();
}

void Check::finish() {
	ending_ = true;
	step_.after(0, [this] { teardown(); });
}

// Nothing of the check stays: the probes, then every program it started.
void Check::teardown() {
	list_probe_.reset();
	login_.reset();
	shell_.reset();
	children_.end_all(grace_ms, [this] {
		if (master_ != nullptr) {
			master_->remove_control_path();
		}
		finished_(passed_all_ ? 0 : 1);
	});
}

void Check::then(std::function<void()> next) {
	step_.after(0, [this, next = std::move(next)] {
		if (!ending_) {
			next();
		}
	});
}

MacAccess Check::access() const {
	return {
		.user = account_.user,
		.host = endpoint_->host,
		.ssh_port = account_.connection == Connection::direct ? 0 : endpoint_->port,
		.direct = account_.connection == Connection::direct,
		.clipboard = account_.clipboard,
	};
}

} // namespace remote
