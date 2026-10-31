import QtQuick
import QtTest
import "remote_mac_bridge.js" as Bridge

// The raise, close and resize scripts of src/remote/mac/scripts/, as the session sends them (the
// parts of src/remote/mac/scripts.cpp), run against a model of the Mac (remote_mac_bridge.js): which
// accessibility window each one acts on, and that a window off the Mac's screen closes; and the
// window-list script's word on whether the Mac is locked. Run by qmltestrunner (meson test -C
// build remote-mac-scripts); it reads the scripts' files, so the test sets QML_XHR_ALLOW_FILE_READ.
TestCase {
	name: "RemoteMacScripts"

	readonly property int pid: 400

	function source(name) {
		var request = new XMLHttpRequest()
		request.open("GET", Qt.resolvedUrl("../src/remote/mac/scripts/" + name + ".js"), false)
		request.send()
		verify(request.responseText.length > 0, name + ".js was not read")
		return request.responseText
	}

	function script(name) {
		return [source("common"), source("ax"), source(name)]
	}

	function run(mac, name, args) {
		return Bridge.execute(mac, script(name), args)
	}

	// Two untitled windows of one app, and a helper window of it in front of the first that its
	// accessibility does not list: the second is in front, and ranked among the untitled windows
	// of the app it would be first.
	function editor() {
		return Bridge.mac({
			windows: [
				{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300},
				{id: 90, pid: pid, title: "", x: 0, y: 0, width: 50, height: 50, accessible: false},
				{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
			],
			axOrder: [11, 12],
		})
	}

	function test_close_of_the_second_untitled_window_closes_the_second() {
		var mac = editor()
		compare(run(mac, "close", [pid, 12]).ok, true)
		compare(mac.closed, [12])
	}

	function test_close_of_the_first_untitled_window_closes_the_first() {
		var mac = editor()
		compare(run(mac, "close", [pid, 11]).ok, true)
		compare(mac.closed, [11])
	}

	function test_resize_of_the_second_untitled_window_sizes_the_second() {
		var mac = editor()
		compare(run(mac, "resize", [pid, 12, 640, 480]).ok, true)
		compare(Object.keys(mac.sizes), ["12"])
		compare(mac.sizes[12].width, 640)
		compare(mac.sizes[12].height, 480)
	}

	function test_raise_of_the_second_untitled_window_raises_the_second() {
		var mac = editor()
		compare(run(mac, "raise", [pid, 12]).ok, true)
		compare(mac.raised, [12])
		compare(mac.frontmost, [pid])
	}

	// Without Screen Recording the window list gives no titles while accessibility has them.
	function test_titles_withheld_by_the_list_do_not_matter() {
		var mac = Bridge.mac({
			windows: [
				{id: 21, pid: pid, title: undefined, axTitle: "Notes", x: 10, y: 20, width: 300, height: 200},
				{id: 22, pid: pid, title: undefined, axTitle: "Todo", x: 40, y: 50, width: 300, height: 200},
			],
		})
		compare(run(mac, "close", [pid, 22]).ok, true)
		compare(mac.closed, [22])
	}

	function test_windows_of_one_title_are_told_apart() {
		var mac = Bridge.mac({
			windows: [
				{id: 31, pid: pid, title: "Untitled", x: 10, y: 20, width: 300, height: 200},
				{id: 32, pid: pid, title: "Untitled", x: 40, y: 50, width: 300, height: 200},
				{id: 33, pid: pid, title: "Untitled", x: 70, y: 80, width: 300, height: 200},
			],
			axOrder: [33, 31, 32],
		})
		compare(run(mac, "close", [pid, 31]).ok, true)
		compare(mac.closed, [31])
	}

	function test_another_apps_window_of_that_id_is_none() {
		var mac = editor()
		var reply = run(mac, "close", [pid + 1, 12])
		compare(reply.ok, false)
		compare(mac.closed, [])
	}

	function test_a_window_the_list_does_not_have_is_none() {
		var mac = editor()
		var reply = run(mac, "close", [pid, 77])
		compare(reply.ok, false)
		verify(reply.reason.indexOf("77") >= 0, reply.reason)
		compare(mac.closed, [])
	}

	// An accessibility list without the window (another Space's) leaves the window alone, and
	// does not close one of the app's other windows in its place.
	function test_a_window_accessibility_does_not_list_is_not_replaced() {
		var mac = Bridge.mac({
			windows: [
				{id: 41, pid: pid, title: "", x: 10, y: 20, width: 300, height: 200},
				{id: 42, pid: pid, title: "", x: 40, y: 50, width: 300, height: 200, accessible: false, minimized: true},
			],
		})
		var reply = run(mac, "close", [pid, 42])
		compare(reply.ok, false)
		compare(mac.closed, [])
	}

	function test_close_of_a_minimized_window_closes_it() {
		var mac = Bridge.mac({
			windows: [
				{id: 51, pid: pid, title: "Slides", x: 10, y: 20, width: 300, height: 200},
				{id: 52, pid: pid, title: "Notes", x: 40, y: 50, width: 300, height: 200, minimized: true},
			],
		})
		compare(run(mac, "close", [pid, 52]).ok, true)
		compare(mac.closed, [52])
	}

	function test_close_of_a_window_of_a_hidden_app_closes_it() {
		var mac = Bridge.mac({
			windows: [
				{id: 61, pid: pid, title: "", x: 10, y: 20, width: 300, height: 200},
				{id: 62, pid: pid, title: "", x: 40, y: 50, width: 300, height: 200},
			],
			apps: {400: {hidden: true}},
			axOrder: [62, 61],
		})
		compare(run(mac, "close", [pid, 61]).ok, true)
		compare(mac.closed, [61])
		compare(mac.unhidden, [])
	}

	function test_a_window_too_small_to_be_one_is_none() {
		var mac = Bridge.mac({
			windows: [
				{id: 71, pid: pid, title: "", x: 10, y: 20, width: 10, height: 10, minimized: true},
			],
		})
		compare(run(mac, "close", [pid, 71]).ok, false)
		compare(mac.closed, [])
	}

	function test_a_resize_still_wants_the_window_on_screen() {
		var mac = Bridge.mac({
			windows: [
				{id: 81, pid: pid, title: "Slides", x: 10, y: 20, width: 300, height: 200, minimized: true},
			],
		})
		compare(run(mac, "resize", [pid, 81, 500, 400]).ok, false)
		compare(Object.keys(mac.sizes), [])
	}

	function test_close_without_a_close_button_says_so() {
		var mac = Bridge.mac({
			windows: [{id: 91, pid: pid, title: "Sheet", x: 10, y: 20, width: 300, height: 200, noCloseButton: true}],
		})
		var reply = run(mac, "close", [pid, 91])
		compare(reply.ok, false)
		compare(reply.reason, "the window has no close button")
	}

	function test_a_refused_press_is_told() {
		var mac = Bridge.mac({
			windows: [{id: 92, pid: pid, title: "Doc", x: 10, y: 20, width: 300, height: 200, closeRefused: true}],
		})
		var reply = run(mac, "close", [pid, 92])
		compare(reply.ok, false)
		verify(reply.reason.indexOf("AXPress") >= 0, reply.reason)
	}

	function test_without_accessibility_nothing_is_touched() {
		var mac = editor()
		mac.trusted = false
		var reply = run(mac, "close", [pid, 12])
		compare(reply.ok, false)
		compare(reply.reason, "Accessibility is not granted to the SSH side")
		compare(mac.closed, [])
	}

	// A Mac with no private call to number windows: each is told by its place and size.
	function noNumbers(windows) {
		return Bridge.mac({windows: windows, windowNumberCall: false})
	}

	function test_without_numbers_the_frame_names_the_window() {
		var mac = noNumbers([
			{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300},
			{id: 90, pid: pid, title: "", x: 0, y: 0, width: 50, height: 50, accessible: false},
			{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
		])
		compare(run(mac, "close", [pid, 12]).ok, true)
		compare(mac.closed, [12])
	}

	function test_without_numbers_a_frame_within_a_point_is_the_same() {
		var mac = noNumbers([
			{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300, axFrame: {x: 300.4, y: 79.6, width: 400.5, height: 299.5}},
			{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
		])
		compare(run(mac, "close", [pid, 12]).ok, true)
		compare(mac.closed, [12])
	}

	function test_without_numbers_a_frame_that_differs_is_another_window() {
		var mac = noNumbers([
			{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300, axFrame: {x: 303, y: 80, width: 400, height: 300}},
		])
		compare(run(mac, "close", [pid, 12]).ok, false)
		compare(mac.closed, [])
	}

	function test_without_numbers_two_windows_of_one_frame_are_not_guessed() {
		var mac = noNumbers([
			{id: 12, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
			{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
		])
		var reply = run(mac, "close", [pid, 12])
		compare(reply.ok, false)
		compare(mac.closed, [])
	}

	function test_without_numbers_the_frame_cannot_be_read() {
		var mac = noNumbers([
			{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300},
		])
		mac.frames = false
		compare(run(mac, "close", [pid, 12]).ok, false)
		compare(mac.closed, [])
	}

	function test_without_numbers_a_minimized_window_closes_by_its_frame() {
		var mac = noNumbers([
			{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300, minimized: true},
			{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
		])
		compare(run(mac, "close", [pid, 12]).ok, true)
		compare(mac.closed, [12])
	}

	// The call numbers every window but one: that one is told by its frame.
	function test_a_window_the_call_cannot_number_is_told_by_its_frame() {
		var mac = Bridge.mac({
			windows: [
				{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300, noNumber: true},
				{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
			],
			axOrder: [11, 12],
		})
		compare(run(mac, "close", [pid, 12]).ok, true)
		compare(mac.closed, [12])
	}

	function test_the_numbered_window_wins_over_one_of_its_frame() {
		var mac = Bridge.mac({
			windows: [
				{id: 12, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
				{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300},
			],
		})
		compare(run(mac, "close", [pid, 11]).ok, true)
		compare(mac.closed, [11])
	}

	// A minimized window comes back before it is raised, by its own number as well.
	function test_raise_of_a_minimized_window_unminimizes_that_one() {
		var mac = Bridge.mac({
			windows: [
				{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300, minimized: true},
				{id: 11, pid: pid, title: "", x: 100, y: 120, width: 400, height: 300, minimized: true},
			],
			axOrder: [11, 12],
		})
		compare(run(mac, "raise", [pid, 12]).ok, true)
		compare(mac.unminimized, [12])
		compare(mac.raised, [12])
	}

	function test_raise_of_a_hidden_apps_window_unhides_the_app() {
		var mac = Bridge.mac({
			windows: [{id: 12, pid: pid, title: "", x: 300, y: 80, width: 400, height: 300}],
			apps: {400: {hidden: true}},
		})
		compare(run(mac, "raise", [pid, 12]).ok, true)
		compare(mac.unhidden, [pid])
		compare(mac.raised, [12])
	}

	// The window-list script's first line: it polls for ever, and the model stops it at its first
	// wait.
	function listed(description) {
		description.polls = 0
		return Bridge.execute(Bridge.mac(description), [source("common"), source("window-list")], [])
	}

	readonly property var todo: ({id: 41, pid: pid, app: "Notes", title: "Todo", x: 200, y: 120, width: 600, height: 400})
	readonly property var menuBar: ({id: 7, pid: 150, app: "Window Server", title: "Menubar", x: 0, y: 0, width: 1680,
		height: 24, layer: 24})
	// what the test Mac's Window Server shows in its menu bar while a viewer watches
	readonly property var indicator: ({id: 9, pid: 150, app: "Window Server", title: "StatusIndicator", x: 1518, y: 3,
		width: 10, height: 18, layer: 2147483630})

	// The lock screen of the test Mac: two loginwindow windows and the Window Server's shield, each
	// over the whole display.
	function lockScreen() {
		return [
			{id: 3, pid: 150, app: "Window Server", title: "", x: 0, y: 0, width: 1680, height: 1050, layer: 2147483646},
			{id: 5, pid: 120, app: "loginwindow", title: "", x: 0, y: 0, width: 1680, height: 1050, layer: 2001},
			{id: 4, pid: 120, app: "loginwindow", title: "", x: 0, y: 0, width: 1680, height: 1050, layer: 2000},
		]
	}

	function test_a_watched_mac_is_not_locked() {
		var line = listed({windows: [indicator, menuBar, todo]})
		compare(line.locked, false)
		compare(line.windows.length, 3)
	}

	function test_the_lock_screen_is_locked_when_the_session_says_nothing() {
		compare(listed({windows: [indicator].concat(lockScreen(), [menuBar, todo])}).locked, true)
	}

	function test_a_locked_session_is_locked() {
		compare(listed({windows: [menuBar, todo],
			session: {CGSSessionScreenIsLocked: true, kCGSSessionOnConsoleKey: true}}).locked, true)
	}

	function test_another_user_on_the_console_is_locked() {
		compare(listed({windows: [menuBar, todo], session: {kCGSSessionOnConsoleKey: false}}).locked, true)
	}

	function test_a_high_window_short_of_a_display_is_no_lock_screen() {
		var shy = {id: 6, pid: 150, app: "Window Server", title: "", x: 0, y: 0, width: 1680, height: 1000, layer: 2000}
		compare(listed({windows: [shy, menuBar, todo], session: null}).locked, false)
	}

	function test_a_shield_over_the_second_display_is_the_lock_screen() {
		var second = {id: 8, pid: 150, app: "Window Server", title: "", x: 1680, y: 0, width: 1920, height: 1080,
			layer: 2147483646}
		compare(listed({windows: [second, menuBar, todo], session: null,
			displays: [{x: 0, y: 0, width: 1680, height: 1050, scale: 2}, {x: 1680, y: 0, width: 1920, height: 1080, scale: 1}]
		}).locked, true)
	}
}
