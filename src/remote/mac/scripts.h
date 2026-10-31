#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// The Mac's side of a session (docs/intents/apps/remote-desktops.md, A Mac): five JXA scripts
// the program carries and runs over SSH with `osascript`, and the one line each answers with.
// Nothing is installed on the Mac; each script travels on the command's standard input.
namespace remote::mac {

enum class Script { window_list, raise, close, resize, app_icon };

// What each script's first line starts with; the script's name follows it.
inline constexpr std::string_view marker_prefix = "// wayland-canvas-remote: ";

// What raise, close and resize answer when Accessibility is not granted to the SSH side.
inline constexpr std::string_view accessibility_refusal = "Accessibility is not granted to the SSH side";

// `window-list`, `raise`, `close`, `resize` or `app-icon`: the name on the script's marker line.
std::string_view script_name(Script script);

// The script's JXA text, its marker line first.
std::string script_source(Script script);

// A script to run over SSH. The caller writes `input` to the command's standard input and
// closes it: osascript starts the script once it has read it to the end.
//
// Where a plain SSH session can neither read the window list nor use Accessibility, the scripts
// run in the user's desktop session through sudo: `sudo -S -p '' launchctl asuser "$(id -u)" `
// goes before the interpreter, and `input` starts with the account's password and a newline.
// `sudo -S` reads that one line and leaves the rest to the command, so the password is in no
// argument.
struct Command {
	// What the Mac's shell runs: `osascript -l JavaScript -` and the script's arguments, behind
	// the sudo words when there is a password.
	std::string line;
	// The script, after the password's line when there is one.
	std::string input;
};

// Each command takes the account's password as `sudo_password`: empty runs the script in the
// SSH session as it is, non-empty through sudo as above.

// Prints the window list's lines for as long as it runs: one on each change, and an empty line
// after two quiet seconds, whose write to a connection that is gone ends the script.
Command window_list_command(std::string_view sudo_password = {});

// Bring the window `window` of the app `pid` to the front: AXRaise of the window with
// AXFrontmost of its app, or the app's activation where AXRaise is refused. A window that is
// off screen (minimized, of a hidden app or on another Space) comes back first.
Command raise_command(int pid, std::int64_t window, std::string_view sudo_password = {});

// Press the window's close button.
Command close_command(int pid, std::int64_t window, std::string_view sudo_password = {});

// Set the window's AXSize, in points.
Command resize_command(int pid, std::int64_t window, int width, int height,
	std::string_view sudo_password = {});

// Print the icon of the app with this bundle identifier, drawn at each of `sizes` pixels into
// memory on the Mac (no file is written there): one line, which parse_app_icon reads.
Command app_icon_by_bundle_command(std::string_view bundle, std::span<const int> sizes);

// The same for the running app with process id `pid`, for an app that has no bundle identifier.
Command app_icon_by_pid_command(int pid, std::span<const int> sizes);

// What raise, close and resize print: one line.
struct Reply {
	bool ok = false;
	// Why not, when it did not work.
	std::string reason;
};

// Reads that line. One that is not an answer is a failed one whose reason says so.
Reply parse_reply(std::string_view line);

} // namespace remote::mac
