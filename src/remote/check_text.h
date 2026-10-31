#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "remote/keyring.h"

// What `wayland-canvas-remote check` says (docs/intents/apps/remote-desktops.md, The check): the
// line each part prints, and for each way a part can end what it found and, when it failed, what to
// change on the Mac. Nothing here runs anything.
namespace remote {

// The most bytes of a window's app name, or of its title, that window_words() carries.
inline constexpr std::size_t max_window_word_bytes = 80;
// The most bytes of a line's detail, or of its fix, that part_line() prints.
inline constexpr std::size_t max_check_text_bytes = 1024;

// The macOS parts, in the order they are printed.
enum class MacPart { address, login, remote_login, window_list, titles, raise };

std::string_view part_name(MacPart part);
std::string_view part_label(MacPart part);

// One part of a check, as the Remote page lists it.
struct CheckPart {
	// The name the line carries: `address`, `remote-login` and so on
	std::string part;
	std::string label;
	bool ok = false;
	// Not looked at because a part it needs failed; never ok
	bool skipped = false;
	// What was found, on one line
	std::string detail;
	// What to change on the machine; empty unless the part failed
	std::string fix;

	bool operator==(const CheckPart &) const = default;
};

// The line `check` prints for `part` on standard output: one JSON object, no newline. Its detail
// and fix lose their control characters and are cut to max_check_text_bytes: the Mac's text is in
// them, and a terminal reads this line.
std::string part_line(const CheckPart &part);

// A part that was not looked at: "Not checked: needs <label of needs>", or `why` in place of that.
CheckPart not_checked(MacPart part, MacPart needs);
CheckPart not_checked(MacPart part, std::string_view why);

// How the account reaches its Mac, for the sentences that tell the user what to type.
struct MacAccess {
	std::string user;
	// The host without brackets
	std::string host;
	// The port the address names for Remote Login; 0 when it names none
	int ssh_port = 0;
	// The account connects to Screen Sharing directly, so Remote Login serves the commands alone
	bool direct = false;
	// The account shares the clipboard, which Remote Login carries
	bool clipboard = true;
};

// The address part
CheckPart address_answers(std::string_view host, int port);
// `address` is no host name or IP address.
CheckPart address_malformed(std::string_view address);
// The host does not resolve, or is this machine; `sentence` says which.
CheckPart address_refused(std::string_view sentence);
// Nothing answers on `port`; `why` is what the connect said.
CheckPart address_silent(const MacAccess &access, int port, std::string_view why);

// The login part
CheckPart login_accepted(std::string_view user);
CheckPart login_keyring(KeyringFailure failure, std::string_view user);
// `reason` is what the RFB client, or the way to Screen Sharing, said.
CheckPart login_failed(std::string_view user, std::string_view reason);

// The Remote Login part: `version` is the Mac's ProductVersion.
CheckPart remote_login_answers(std::string_view version);
// Remote Login did not let this machine in; `sentence` is ssh's, as the session says it.
CheckPart remote_login_refused(const MacAccess &access, std::string_view sentence);
// Remote Login let this machine in, but a command did not run.
CheckPart remote_login_no_command(const MacAccess &access);

// The window list part
CheckPart window_list_found(int windows, int ordinary);
CheckPart window_list_locked();
// The script printed no list: `why` is what ssh or osascript said.
CheckPart window_list_refused(const MacAccess &access, std::string_view why);
// The script printed a line that is no list: `why` is the parser's reason.
CheckPart window_list_unreadable(std::string_view why);

// The titles part
CheckPart titles_found(int titled, int windows);
CheckPart titles_missing(int windows);
// No ordinary window is open, so there is no title to read.
CheckPart titles_no_window();

// What lets the Mac's commands use Accessibility: the steps the raise part gives, and what a refused
// close is told with.
std::string accessibility_steps();

// The raise part. `window` is window_words().
CheckPart raise_done(std::string_view window);
CheckPart raise_refused(std::string_view window, std::string_view reason);
CheckPart raise_no_command(const MacAccess &access, std::string_view window);

// `"Documents" of Finder`, or `a window of Finder` when the Mac gave no title. The app and the
// title are bounded_line() to max_window_word_bytes each.
std::string window_words(std::string_view app, std::string_view title);

// What a Windows account's check says: it covers macOS only.
CheckPart windows_machine();

} // namespace remote
