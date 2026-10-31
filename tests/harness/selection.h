#pragma once

// The seat's selection as a scenario drives and reads it: text the compositor itself offers, as a
// client that copied would, and the text of whatever else owns it.

#include <string>

namespace harness {

// The compositor offers `text` as the selection, as plain text.
void own_selection_text(std::string text);
// How many times a client has asked an own_selection_text selection for its text, ask_selection()
// included.
int selection_sends();
// The selection is the one own_selection_text made last.
bool selection_is_own();
// Some client owns the selection.
bool selection_is_a_clients();

// Asks the selection's owner for its text; selection_read() collects the answer.
void ask_selection();
// True once the answer is complete, or when there is none to wait for. False while the owner is
// still writing.
bool selection_read();
// The text collected since the last ask_selection().
const std::string &selection_text();

} // namespace harness
