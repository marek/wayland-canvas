// Unit tests for src/remote/clipboard_sync.cpp: when the session's clipboard moves, as the
// decisions the policy returns for each event. Run via `meson test` (test 'remote-clipboard').

#include <format>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <variant>

#include "check.h"
#include "remote/clipboard_sync.h"

namespace {

using unit::check;
using namespace remote;
using Decision = ClipboardSync::Decision;
using Push = ClipboardSync::Push;
using Pull = ClipboardSync::Pull;
using Own = ClipboardSync::Own;

std::string show(const std::optional<Decision> &decision) {
	if (!decision) {
		return "nothing";
	}
	if (const auto *push = std::get_if<Push>(&*decision)) {
		return std::format("push({})", push->text);
	}
	if (const auto *own = std::get_if<Own>(&*decision)) {
		return std::format("own({})", own->text);
	}
	return "pull()";
}

void expect_nothing(const std::optional<Decision> &got,
	std::source_location where = std::source_location::current()) {
	check(!got, std::format("got {}, expected nothing", show(got)), where);
}

void expect_push(const std::optional<Decision> &got, std::string_view text,
	std::source_location where = std::source_location::current()) {
	const Push *push = got ? std::get_if<Push>(&*got) : nullptr;
	check(push != nullptr && push->text == text,
		std::format("got {}, expected push({})", show(got), text), where);
}

void expect_pull(const std::optional<Decision> &got,
	std::source_location where = std::source_location::current()) {
	check(got && std::holds_alternative<Pull>(*got), std::format("got {}, expected pull()", show(got)),
		where);
}

void expect_own(const std::optional<Decision> &got, std::string_view text,
	std::source_location where = std::source_location::current()) {
	const Own *own = got ? std::get_if<Own>(&*got) : nullptr;
	check(own != nullptr && own->text == text,
		std::format("got {}, expected own({})", show(got), text), where);
}

void an_account_that_does_not_share_moves_nothing() {
	ClipboardSync sync(false);
	expect_nothing(sync.keyboard_entered("text here"));
	expect_nothing(sync.remote_changed());
	expect_nothing(sync.remote_text("text there"));
	expect_nothing(sync.keyboard_left());
	expect_nothing(sync.keyboard_entered("other text"));
	expect_nothing(sync.keyboard_left());
}

void the_keyboard_entering_pushes_the_local_text() {
	ClipboardSync sync(true);
	expect_push(sync.keyboard_entered("copied here"), "copied here");
}

void the_keyboard_entering_pushes_only_what_changed_since_the_last_sync() {
	ClipboardSync sync(true);
	expect_push(sync.keyboard_entered("first"), "first");
	expect_pull(sync.keyboard_left());
	expect_nothing(sync.keyboard_entered("first"));
	expect_pull(sync.keyboard_left());
	expect_push(sync.keyboard_entered("second"), "second");
	expect_pull(sync.keyboard_left());
	// The text before is a change again once another has been synced.
	expect_push(sync.keyboard_entered("first"), "first");
}

void a_selection_without_text_moves_nothing() {
	ClipboardSync sync(true);
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_nothing(sync.keyboard_entered(std::string_view{}));
	// Entering again with a selection that has text pushes it: the keyboard being in does not matter.
	expect_push(sync.keyboard_entered("text"), "text");
	// An image on the selection, or a cleared one, leaves the machine's text as it is.
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_nothing(sync.keyboard_entered("text"));
}

void remote_text_without_text_changes_nothing() {
	ClipboardSync sync(true);
	expect_nothing(sync.remote_text(""));
	expect_push(sync.keyboard_entered("kept"), "kept");
	expect_nothing(sync.remote_text(""));
	// The local text stays the synced one, so entering again pushes nothing.
	expect_pull(sync.keyboard_left());
	expect_nothing(sync.keyboard_entered("kept"));
}

void the_machine_changing_pulls_while_a_window_has_the_keyboard() {
	ClipboardSync sync(true);
	expect_nothing(sync.remote_changed());
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_pull(sync.remote_changed());
	expect_pull(sync.remote_changed());
	expect_pull(sync.keyboard_left());
	expect_nothing(sync.remote_changed());
}

void the_keyboard_leaving_pulls() {
	ClipboardSync sync(true);
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_pull(sync.keyboard_left());
	// Leaving with no window in has nothing to pull for.
	expect_nothing(sync.keyboard_left());
}

void pulled_text_that_changed_becomes_the_local_selection() {
	ClipboardSync sync(true);
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_own(sync.remote_text("copied there"), "copied there");
	// The same text again, as the machine's answer to the next pull, is no change.
	expect_nothing(sync.remote_text("copied there"));
	expect_own(sync.remote_text("then this"), "then this");
}

void the_answer_to_a_pull_is_taken_after_the_keyboard_left() {
	ClipboardSync sync(true);
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_pull(sync.keyboard_left());
	expect_own(sync.remote_text("copied there"), "copied there");
}

// The machine echoing the text just pushed to it is not new text.
void the_machine_echoing_a_push_is_not_a_change() {
	ClipboardSync sync(true);
	expect_push(sync.keyboard_entered("from here"), "from here");
	expect_pull(sync.remote_changed());
	expect_nothing(sync.remote_text("from here"));
}

// The local selection the session just made is not pushed back when the keyboard returns.
void the_selection_the_session_made_is_not_pushed_back() {
	ClipboardSync sync(true);
	expect_nothing(sync.keyboard_entered(std::nullopt));
	expect_own(sync.remote_text("from there"), "from there");
	expect_pull(sync.keyboard_left());
	expect_nothing(sync.keyboard_entered("from there"));
	expect_pull(sync.keyboard_left());
	// A copy here, then, is pushed on the next entry.
	expect_push(sync.keyboard_entered("copied here"), "copied here");
}

void the_keyboard_moving_between_the_sessions_windows_pulls_then_pushes() {
	ClipboardSync sync(true);
	expect_push(sync.keyboard_entered("first"), "first");
	expect_pull(sync.keyboard_left());
	expect_nothing(sync.keyboard_entered("first"));
	expect_pull(sync.remote_changed());
	expect_own(sync.remote_text("second"), "second");
	expect_pull(sync.keyboard_left());
	// The window the keyboard goes to finds the selection the pull made.
	expect_nothing(sync.keyboard_entered("second"));
}

void text_is_utf8_and_goes_through_unchanged() {
	const std::string text = "h\xc3\xa9llo \xe2\x80\x94 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e \xf0\x9f\x98\x80\n\ttab";
	ClipboardSync sync(true);
	expect_push(sync.keyboard_entered(text), text);
	expect_pull(sync.keyboard_left());
	expect_nothing(sync.keyboard_entered(text));

	ClipboardSync other(true);
	expect_nothing(other.keyboard_entered(std::nullopt));
	expect_own(other.remote_text(text), text);
	expect_nothing(other.remote_text(text));
}

} // namespace

int main() {
	an_account_that_does_not_share_moves_nothing();
	the_keyboard_entering_pushes_the_local_text();
	the_keyboard_entering_pushes_only_what_changed_since_the_last_sync();
	a_selection_without_text_moves_nothing();
	remote_text_without_text_changes_nothing();
	the_machine_changing_pulls_while_a_window_has_the_keyboard();
	the_keyboard_leaving_pulls();
	pulled_text_that_changed_becomes_the_local_selection();
	the_answer_to_a_pull_is_taken_after_the_keyboard_left();
	the_machine_echoing_a_push_is_not_a_change();
	the_selection_the_session_made_is_not_pushed_back();
	the_keyboard_moving_between_the_sessions_windows_pulls_then_pushes();
	text_is_utf8_and_goes_through_unchanged();
	return unit::summary();
}
