#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>

// When a remote session's clipboard moves (docs/intents/apps/remote-desktops.md, Clipboard): the
// policy alone. It answers each event with what the session is to do and does no I/O. Nothing here
// links wlroots.
namespace remote {

// The text on the two clipboards is UTF-8. A selection without text, or with an empty one, moves
// nothing, and an account that does not share its clipboard moves nothing at all.
//
// - The keyboard entering one of the session's windows pushes the local selection's text to the
//   machine when it differs from the text the two last agreed on.
// - While one of the session's windows has the keyboard, the machine saying its clipboard changed
//   pulls its text, and so does the keyboard leaving, which takes what was copied there.
// - Text pulled that differs from the text the two last agreed on becomes the local selection.
class ClipboardSync {
public:
	// Set the machine's clipboard to `text`.
	struct Push {
		std::string text;
	};
	// Read the text on the machine's clipboard, and tell `remote_text` what came.
	struct Pull {};
	// Make `text` the local selection.
	struct Own {
		std::string text;
	};
	using Decision = std::variant<Push, Pull, Own>;

	// `shared` is the account's `clipboard` option.
	explicit ClipboardSync(bool shared) : shared_(shared) {}

	// The keyboard entered one of the session's windows. `local_text` is the local selection's
	// text, empty when the selection has none.
	std::optional<Decision> keyboard_entered(std::optional<std::string_view> local_text);

	// The keyboard left the session's windows. Between two windows of the session the keyboard
	// leaves one and enters the other, in that order.
	std::optional<Decision> keyboard_left();

	// The machine says its clipboard changed.
	std::optional<Decision> remote_changed();

	// The text on the machine's clipboard, as a pull asked for it. It is taken when it comes,
	// the keyboard having left meanwhile.
	std::optional<Decision> remote_text(std::string_view text);

private:
	bool shared_;
	bool keyboard_in_ = false;
	// The text both clipboards held at the last sync.
	std::optional<std::string> synced_;
};

} // namespace remote
