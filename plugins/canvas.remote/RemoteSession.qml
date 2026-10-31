import QtQuick
import Quickshell
import Quickshell.Io
import "accounts.js" as Accounts

// One account's session, as its state file says it
// ($XDG_RUNTIME_DIR/wayland-canvas-remote/<id>.json, docs/intents/apps/remote-desktops.md).
// The session runs on without the shell, so a reload makes this again from the file.
// A row `watching` its file reads it every second: the file is not there until the
// session writes it, and a session that dies leaves it as it was. Connect and
// Disconnect are the page's buttons' and the connect action's alike.
Item {
	id: root

	property string accountId: ""
	property bool watching: false
	// The plugin's own api: null runs the program with no account allowed windows one by
	// one, the fail-safe default (docs/intents/apps/remote-desktops.md, Accounts).
	property var api: null

	readonly property bool allowOneByOne: api !== null && api.plugin !== undefined
		&& api.plugin.settings.windowsOneByOne === true

	// "none", "connecting", "connected" or "ended"; `reason` is the sentence of an ended one.
	property string phase: "none"
	property string reason: ""
	property int pid: 0

	readonly property bool running: phase === "connecting" || phase === "connected"
	readonly property string directory: {
		var runtime = Quickshell.env("XDG_RUNTIME_DIR")
		return runtime !== null && runtime.charAt(0) === "/"
			? runtime + "/" + Accounts.program : ""
	}

	FileView {
		id: stateFile
		path: root.directory !== "" && Accounts.validId(root.accountId)
			? root.directory + "/" + root.accountId + ".json" : ""
		blockLoading: true
		blockAllReads: true
		printErrors: false
	}

	FileView {
		id: cmdline
		blockLoading: true
		blockAllReads: true
		printErrors: false
	}

	Timer {
		interval: 1000
		running: root.watching
		repeat: true
		onTriggered: root.refresh()
	}

	// Whether `pid` is a running session: its /proc entry names the program.
	function alive(pid) {
		if (pid <= 0) {
			return false
		}
		cmdline.path = "/proc/" + pid + "/cmdline"
		cmdline.reload()
		return Accounts.runsAs(cmdline.text())
	}

	function refresh() {
		if (stateFile.path === "") {
			phase = "none"
			reason = ""
			pid = 0
			return
		}
		stateFile.reload()
		var read = Accounts.readState(stateFile.text(), alive)
		phase = read.phase
		reason = read.reason
		pid = read.pid
	}

	// Starts the session, detached: it outlives a reload of the shell. A session that is
	// connecting or connected is left alone.
	function connect() {
		refresh()
		if (running || !Accounts.validId(accountId)) {
			return
		}
		if (allowOneByOne) {
			Quickshell.execDetached([Accounts.program, "connect", accountId])
		} else {
			Quickshell.execDetached([Accounts.program, "connect", accountId, "--force-one-screen"])
		}
	}

	// SIGTERM to the session; refresh() has only left it running when its pid is the program's.
	function disconnect() {
		refresh()
		if (running) {
			Quickshell.execDetached(["kill", "-TERM", "--", String(pid)])
		}
	}

	onAccountIdChanged: refresh()
	Component.onCompleted: refresh()
}
