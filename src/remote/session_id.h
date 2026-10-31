#pragma once

#include <string>
#include <string_view>

// The id of an account's session of xdg-session-management-v1, kept in
// `$XDG_STATE_HOME/wayland-canvas-remote/<account id>.session`
// (docs/intents/apps/remote-desktops.md, At login): made at the account's first connect, asked
// for at every connect after. The file is one line, the id the compositor made.
namespace remote {

// The file's path; empty when `account_id` is not a valid account id or no state directory is
// known, so no id leaves the directory.
std::string session_id_path(std::string_view account_id);

// The id the file holds; empty when there is no file or it holds none a compositor made (an
// id of no characters, of control characters, or of more than 255 bytes).
std::string read_session_id(std::string_view account_id);

// Writes the id, making the directory when it is missing; false when it cannot be written.
bool write_session_id(std::string_view account_id, std::string_view id);

} // namespace remote
