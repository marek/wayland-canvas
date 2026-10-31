#pragma once

#include <string>
#include <string_view>

// The sentences a session's state file and notifications carry when the Mac cannot be reached or
// the connection goes (docs/intents/apps/remote-desktops.md, Error states), made from what ssh or
// a socket said.
namespace remote {

// The last line of `text` with nothing but its words: no surrounding space, no full stop.
std::string last_line(std::string_view text);

// What follows the last colon of `line`, the way a sentence goes on after its own colon:
// "Connection timed out" in "ssh: connect to host X port 22: Connection timed out" reads as
// "connection timed out". A line with no colon is taken whole.
std::string words_after_colon(std::string_view line);

// `text` with its first letter in upper case, for a reason another library gave as a clause.
std::string capitalized(std::string_view text);

// "<address> cannot be reached: <what>"
std::string unreachable_sentence(std::string_view address, std::string_view what);

// "The connection to <address> dropped", then the last line of `detail` when it has one.
std::string dropped_sentence(std::string_view address, std::string_view detail);

// "The Mac did not close <window>: <reason>", and what to grant when the reason is that
// Accessibility is not. `window` is window_words().
std::string close_refused_sentence(std::string_view window, std::string_view reason);

} // namespace remote
