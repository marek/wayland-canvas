import QtQuick
import QtTest
import "../plugins/canvas.power/logoutChoice.js" as LogoutChoice

// plugins/canvas.power/logoutChoice.js: the switch under the Log out question
// and what Log out is called with. Run by qmltestrunner (meson test -C build
// logout-choice).
TestCase {
	name: "LogoutChoice"

	function settings(restore) {
		return {session: {restore: restore}}
	}

	function test_settings_never_read_name_no_reopen() {
		verify(!LogoutChoice.known(null))
		compare(LogoutChoice.params(null, null), undefined)
		verify(!LogoutChoice.reopen(null, null))
	}

	function test_settings_without_a_session_are_not_known() {
		verify(!LogoutChoice.known({}))
		compare(LogoutChoice.params({}, null), undefined)
	}

	function test_logout_choice_reopens() {
		verify(LogoutChoice.known(settings("logout")))
		verify(LogoutChoice.reopen(settings("logout"), null))
		compare(LogoutChoice.params(settings("logout"), null).reopen, true)
	}

	function test_other_choices_do_not_reopen() {
		compare(LogoutChoice.params(settings("saved"), null).reopen, false)
		compare(LogoutChoice.params(settings("off"), null).reopen, false)
	}

	function test_the_switch_decides_once_turned() {
		compare(LogoutChoice.params(settings("off"), true).reopen, true)
		compare(LogoutChoice.params(settings("logout"), false).reopen, false)
	}
}
