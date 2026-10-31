#include "remote/clipboard_bridge.h"

namespace remote {

namespace {

// pbcopy and pbpaste read and write the locale's encoding, which a login over ssh may leave at
// ASCII.
constexpr const char *copy_command = "LANG=en_US.UTF-8 pbcopy";
constexpr const char *paste_command = "LANG=en_US.UTF-8 pbpaste";

} // namespace

ClipboardBridge::ClipboardBridge(wl::Display &display, bool shared)
	: display_(display), sync_(shared), shared_(shared) {}

void ClipboardBridge::set_shell(MacShell *shell) {
	shell_ = shell;
	if (shell_ != nullptr && keyboard_in_) {
		enter();
	}
}

void ClipboardBridge::keyboard_entered() {
	keyboard_in_ = true;
	if (shell_ != nullptr) {
		enter();
	}
}

void ClipboardBridge::keyboard_left() {
	keyboard_in_ = false;
	entries_++;
	if (shell_ != nullptr) {
		decide(sync_.keyboard_left());
	}
}

void ClipboardBridge::remote_changed() {
	if (shell_ != nullptr) {
		decide(sync_.remote_changed());
	}
}

// Reads the local selection first: whether to push it depends on its text. The compositor sends
// the selection in the batch that carries the keyboard's entry, after it, so the read waits for
// the batch to be done. An account that does not share the clipboard never reads it: the app that
// owns the selection would be asked for text nothing is to do with.
void ClipboardBridge::enter() {
	if (!shared_) {
		return;
	}
	const unsigned entry = ++entries_;
	read_timer_.after(0, [this, entry] { read_selection(entry); });
}

void ClipboardBridge::read_selection(unsigned entry) {
	display_.read_clipboard([this, token = life_.token(), entry](std::optional<std::string> text) {
		if (token.expired() || entry != entries_ || shell_ == nullptr) {
			return;
		}
		decide(sync_.keyboard_entered(text ? std::optional<std::string_view>(*text) : std::nullopt));
	});
}

void ClipboardBridge::decide(std::optional<ClipboardSync::Decision> decision) {
	if (!decision) {
		return;
	}
	if (ClipboardSync::Push *push = std::get_if<ClipboardSync::Push>(&*decision)) {
		shell_->run(copy_command, std::move(push->text), [](std::optional<std::string>) {});
		return;
	}
	if (std::holds_alternative<ClipboardSync::Pull>(*decision)) {
		shell_->run(paste_command, {}, [this, token = life_.token()](std::optional<std::string> text) {
			if (!token.expired() && text) {
				decide(sync_.remote_text(*text));
			}
		});
		return;
	}
	display_.own_clipboard(std::move(std::get<ClipboardSync::Own>(*decision).text));
}

} // namespace remote
