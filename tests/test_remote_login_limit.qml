import QtQuick
import QtTest
import "../plugins/canvas.remote/accounts.js" as Accounts

// plugins/canvas.remote/accounts.js: what a macOS account's user and password may be, since Apple's
// login carries at most 63 bytes of UTF-8 for each. Run by qmltestrunner (meson test -C build
// remote-login-limit).
TestCase {
	name: "RemoteLoginLimit"

	readonly property string euro: "\u20ac"          // three bytes
	readonly property string e_acute: "\u00e9"       // two bytes
	readonly property string grinning: "\ud83d\ude00" // four bytes, a surrogate pair

	function draft(system, user, password) {
		return {name: "Mac", address: "192.0.2.118", system: system, user: user, password: password}
	}

	function problem(user, password) {
		return Accounts.problemWith(draft("macos", user, password), true)
	}

	function test_bytes_of_utf8() {
		compare(Accounts.utf8Length(""), 0)
		compare(Accounts.utf8Length("marek"), 5)
		compare(Accounts.utf8Length(e_acute), 2)
		compare(Accounts.utf8Length(euro), 3)
		compare(Accounts.utf8Length(grinning), 4)
		compare(Accounts.utf8Length("a" + grinning + e_acute), 7)
	}

	function test_sixty_three_bytes_of_either_pass() {
		compare(problem("u".repeat(63), "hunter2"), "")
		compare(problem("marek", "p".repeat(63)), "")
	}

	function test_sixty_four_bytes_of_the_user_are_refused() {
		var said = problem("u".repeat(64), "hunter2")
		verify(said.indexOf("user") >= 0, said)
		verify(said.indexOf("64 bytes") >= 0, said)
		verify(said.indexOf("63") >= 0, said)
	}

	function test_sixty_four_bytes_of_the_password_are_refused() {
		var said = problem("marek", "p".repeat(64))
		verify(said.indexOf("password") >= 0, said)
		verify(said.indexOf("64 bytes") >= 0, said)
	}

	function test_the_limit_counts_bytes_not_characters() {
		// 32 characters, 64 bytes
		verify(problem(e_acute.repeat(32), "hunter2") !== "")
		verify(problem("marek", e_acute.repeat(32)) !== "")
		// 21 characters, 63 bytes
		compare(problem(euro.repeat(21), "hunter2"), "")
		verify(problem(euro.repeat(22), "hunter2") !== "")
		// 15 pairs and a letter: 61 bytes pass, one pair more is 65
		compare(problem(grinning.repeat(15) + "a", "hunter2"), "")
		verify(problem(grinning.repeat(16) + "a", "hunter2") !== "")
	}

	function test_the_user_is_counted_as_saved_and_the_password_as_typed() {
		// the page saves the user trimmed and the password as it was typed
		compare(problem("  " + "u".repeat(63) + "  ", "hunter2"), "")
		verify(problem("marek", "p".repeat(63) + " ") !== "")
	}

	function test_the_sentence_never_holds_the_password() {
		var secret = "s".repeat(70)
		var said = problem("marek", secret)
		verify(said !== "")
		compare(said.indexOf("sss"), -1)
	}

	function test_a_windows_account_is_not_held_to_it() {
		compare(Accounts.problemWith(draft("windows", "u".repeat(100), "p".repeat(100)), true), "")
	}

	function test_an_edit_with_no_new_password_keeps_the_users_limit() {
		compare(Accounts.problemWith(draft("macos", "marek", ""), false), "")
		verify(Accounts.problemWith(draft("macos", "u".repeat(64), ""), false) !== "")
	}

	function test_the_other_problems_come_first() {
		compare(Accounts.problemWith(draft("macos", "", "p".repeat(64)), true), "Give the user to log in as.")
	}
}
