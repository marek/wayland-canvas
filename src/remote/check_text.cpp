#include "remote/check_text.h"

#include <format>

#include "core/json.h"
#include "remote/rfb/client.h"
#include "remote/sentences.h"

namespace remote {

namespace {

constexpr const char *sharing = "System Settings > General > Sharing";
// The program macOS credits a Remote Login session's privacy grants to.
constexpr const char *ssh_program = "/usr/libexec/sshd-keygen-wrapper";

CheckPart passed(MacPart part, std::string detail) {
	return {std::string(part_name(part)), std::string(part_label(part)), true, false, std::move(detail), {}};
}

CheckPart failed(MacPart part, std::string detail, std::string fix) {
	return {std::string(part_name(part)), std::string(part_label(part)), false, false, std::move(detail),
		std::move(fix)};
}

// `-p <port> ` when the address names Remote Login's port.
std::string port_option(const MacAccess &access) {
	return access.ssh_port != 0 ? std::format("-p {} ", access.ssh_port) : std::string();
}

// What the user types to see what ssh itself says.
std::string ssh_words(const MacAccess &access) {
	return std::format("ssh {}{}@{}", port_option(access), access.user, access.host);
}

// What lets this machine into Remote Login.
std::string remote_login_steps(const MacAccess &access) {
	return std::format("Turn on Remote Login in {}, allow {} there, and install this machine's key: "
		"ssh-copy-id {}{}@{}", sharing, access.user, port_option(access), access.user, access.host);
}

// What grants a privacy permission to the program Remote Login's commands run as.
std::string grant_steps(std::string_view grant, std::string_view pane) {
	return std::format("Grant {} to {}: System Settings > Privacy & Security > {}, press +, then "
		"Cmd+Shift+G and type that path.", grant, ssh_program, pane);
}

std::string count_windows(int count) {
	return count == 1 ? "1 window" : std::format("{} windows", count);
}

} // namespace

std::string_view part_name(MacPart part) {
	switch (part) {
	case MacPart::address:
		return "address";
	case MacPart::login:
		return "login";
	case MacPart::remote_login:
		return "remote-login";
	case MacPart::window_list:
		return "window-list";
	case MacPart::titles:
		return "titles";
	case MacPart::raise:
		return "raise";
	}
	return {};
}

std::string_view part_label(MacPart part) {
	switch (part) {
	case MacPart::address:
		return "Address";
	case MacPart::login:
		return "Login";
	case MacPart::remote_login:
		return "Remote Login";
	case MacPart::window_list:
		return "Window list";
	case MacPart::titles:
		return "Titles";
	case MacPart::raise:
		return "Raise";
	}
	return {};
}

std::string part_line(const CheckPart &part) {
	return object_text([&part](JsonBuilder *builder) {
		json_builder_set_member_name(builder, "part");
		json_builder_add_string_value(builder, part.part.c_str());
		json_builder_set_member_name(builder, "ok");
		json_builder_add_boolean_value(builder, part.ok);
		if (part.skipped) {
			json_builder_set_member_name(builder, "skipped");
			json_builder_add_boolean_value(builder, true);
		}
		json_builder_set_member_name(builder, "label");
		json_builder_add_string_value(builder, part.label.c_str());
		json_builder_set_member_name(builder, "detail");
		json_builder_add_string_value(builder, bounded_line(part.detail, max_check_text_bytes).c_str());
		json_builder_set_member_name(builder, "fix");
		json_builder_add_string_value(builder, bounded_line(part.fix, max_check_text_bytes).c_str());
	});
}

CheckPart not_checked(MacPart part, MacPart needs) {
	return not_checked(part, std::format("needs {}", part_label(needs)));
}

CheckPart not_checked(MacPart part, std::string_view why) {
	return {std::string(part_name(part)), std::string(part_label(part)), false, true,
		std::format("Not checked: {}", why), {}};
}

CheckPart address_answers(std::string_view host, int port) {
	return passed(MacPart::address, std::format("{} answers on port {}", host, port));
}

CheckPart address_malformed(std::string_view address) {
	return failed(MacPart::address, std::format("{} is not a host name or an IP address", address),
		"Write the Mac's IP address, or its host name, in the account's Address, with :port after it when "
		"Remote Login is not on port 22.");
}

CheckPart address_refused(std::string_view sentence) {
	return failed(MacPart::address, std::string(sentence),
		"Write the Mac's own IP address in the account's Address (System Settings > Network on the Mac "
		"shows it): a name that does not resolve here, or that resolves to this machine, cannot reach "
		"the Mac.");
}

CheckPart address_silent(const MacAccess &access, int port, std::string_view why) {
	const char *service = access.direct ? "Screen Sharing" : "Remote Login";
	std::string fix = std::format("Check that the Mac is on, awake and on the same network as this "
		"machine, and that {} is on in {} (it listens on port {}).", service, sharing, port);
	if (!access.direct && access.ssh_port == 0) {
		fix += " When Remote Login is on another port, write it in the address as host:port.";
	}
	return failed(MacPart::address,
		unreachable_sentence(access.host, std::format("nothing answers on port {} ({})", port, why)),
		std::move(fix));
}

CheckPart login_accepted(std::string_view user) {
	return passed(MacPart::login, std::format("Screen Sharing accepted {}", user));
}

CheckPart login_keyring(KeyringFailure failure, std::string_view user) {
	std::string fix;
	switch (failure) {
	case KeyringFailure::no_service:
		fix = std::format("Start a keyring that provides the Secret Service in this session (GNOME Keyring, "
			"KWallet or KeePassXC), then save {}'s password on the Remote page.", user);
		break;
	case KeyringFailure::refused:
		fix = std::format("Unlock the keyring and allow wayland-canvas-remote to read the password, or save "
			"{}'s password again on the Remote page.", user);
		break;
	case KeyringFailure::no_password:
		fix = std::format("Edit the account on the Remote page and enter {}'s password: it is kept in the "
			"keyring.", user);
		break;
	}
	return failed(MacPart::login, std::string(sentence(failure)), std::move(fix));
}

CheckPart login_failed(std::string_view user, std::string_view reason) {
	if (reason == rfb::login_refused) {
		return failed(MacPart::login, std::string(reason),
			std::format("Either the password is wrong: enter {0}'s password again on the Remote page. Or "
				"Screen Sharing does not let {0} in: turn on Screen Sharing in {1}, press its (i) button "
				"and add {0} under Allow access for.", user, sharing));
	}
	return failed(MacPart::login, std::string(reason),
		std::format("Turn on Screen Sharing in {}. This session speaks to Apple's Screen Sharing, which "
			"that switch turns on, not to another VNC server.", sharing));
}

CheckPart remote_login_answers(std::string_view version) {
	return passed(MacPart::remote_login,
		version.empty() ? std::string("macOS") : std::format("macOS {}", version));
}

CheckPart remote_login_refused(const MacAccess &access, std::string_view sentence) {
	std::string fix = remote_login_steps(access);
	if (access.direct) {
		const char *lost = access.clipboard ? "no window list and no clipboard" : "no window list";
		fix = std::format("Without it this account has {}, though its screen works. {}", lost, fix);
	}
	return failed(MacPart::remote_login, std::string(sentence), std::move(fix));
}

CheckPart remote_login_no_command(const MacAccess &access) {
	return failed(MacPart::remote_login, "Remote Login let this machine in, but a command did not run",
		std::format("Run `{} sw_vers` here to see what the Mac says: {}'s shell on the Mac has to run "
			"commands.", ssh_words(access), access.user));
}

CheckPart window_list_found(int windows, int ordinary) {
	return passed(MacPart::window_list,
		std::format("{} on screen, {} of them ordinary", count_windows(windows), ordinary));
}

CheckPart window_list_locked() {
	return failed(MacPart::window_list, "The Mac is locked, or at its login window: it has no windows to list",
		"Unlock the Mac, waking it first if it sleeps. Until then a session shows its screen as one "
		"window.");
}

CheckPart window_list_refused(const MacAccess &access, std::string_view why) {
	return failed(MacPart::window_list, std::format("The Mac refused the window list: {}", why),
		std::format("Run `{} osascript -l JavaScript -e true` here to see why osascript does not run for {} "
			"over Remote Login.", ssh_words(access), access.user));
}

CheckPart window_list_unreadable(std::string_view why) {
	return failed(MacPart::window_list, std::format("The Mac's window list cannot be read: {}", why),
		"The Mac printed a list this program cannot read, which a macOS version it does not know can "
		"do. A session shows the screen as one window until it can.");
}

CheckPart titles_found(int titled, int windows) {
	if (windows == 1) {
		return passed(MacPart::titles, "The window has a title");
	}
	return passed(MacPart::titles, std::format("{} of {} windows have titles", titled, windows));
}

CheckPart titles_missing(int windows) {
	return failed(MacPart::titles,
		windows == 1 ? std::string("The window has no title")
			: std::format("None of {} windows has a title", windows),
		grant_steps("Screen Recording", "Screen & System Audio Recording")
			+ " Until then a window is titled by its app's name.");
}

CheckPart titles_no_window() {
	return failed(MacPart::titles, "No window is open on the Mac, so there is no title to read",
		"Open a window on the Mac, then check again.");
}

std::string accessibility_steps() {
	return grant_steps("Accessibility", "Accessibility");
}

CheckPart raise_done(std::string_view window) {
	return passed(MacPart::raise, std::format("Brought {} to the front", window));
}

CheckPart raise_refused(std::string_view window, std::string_view reason) {
	return failed(MacPart::raise, std::format("The Mac refused to bring {} to the front: {}", window,
			bounded_line(reason, max_reason_bytes)),
		accessibility_steps());
}

CheckPart raise_no_command(const MacAccess &access, std::string_view window) {
	return failed(MacPart::raise, std::format("The command to bring {} to the front did not run", window),
		std::format("Run `{} osascript -l JavaScript -e true` here to see why osascript does not run for {} "
			"over Remote Login.", ssh_words(access), access.user));
}

std::string window_words(std::string_view app, std::string_view title) {
	const std::string app_words = bounded_line(app, max_window_word_bytes);
	const std::string title_words = bounded_line(title, max_window_word_bytes);
	if (title_words.empty()) {
		return std::format("a window of {}", app_words);
	}
	return std::format("\"{}\" of {}", title_words, app_words);
}

CheckPart windows_machine() {
	return {"system", "System", false, false,
		"Windows machines are not supported yet: check covers macOS only", {}};
}

} // namespace remote
