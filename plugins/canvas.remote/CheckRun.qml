import QtQuick
import Quickshell.Io
import "accounts.js" as Accounts

// `wayland-canvas-remote check <id>`: one JSON line per part of the check arrives as
// the session program runs it (docs/intents/apps/remote-desktops.md), and each is a row
// of `parts` at once. `outcome` says how the run ended, "" until then.
Item {
	id: root

	property string accountId: ""
	property var parts: []
	property string outcome: ""
	property bool running: false

	// The run being listened to; a run that was stopped is never heard again.
	property var current: null

	function start(id) {
		stop()
		accountId = id
		running = true
		var made = tool.createObject(root, {command: [Accounts.program, "check", id]})
		current = made
		made.stdout.read.connect(function(line) { take(made, line) })
		made.exited.connect(function(code) {
			made.code = code
			finish(made)
		})
		made.stderr.streamFinished.connect(function() {
			made.said = made.stderr.text.trim().split("\n")[0]
			finish(made)
		})
		// A program that is not there never starts, and never exits.
		made.runningChanged.connect(function() {
			if (!made.running && !made.started && current === made) {
				running = false
				outcome = Accounts.program + " could not be started: is it installed?"
				current = null
				made.destroy()
			}
		})
		made.running = true
	}

	// Forgets the run: its rows go, and a run still going is stopped.
	function stop() {
		if (current !== null) {
			var old = current
			current = null
			old.running = false
		}
		accountId = ""
		parts = []
		outcome = ""
		running = false
	}

	function take(made, line) {
		if (current !== made) {
			return
		}
		var part = Accounts.readPart(line)
		if (part !== null) {
			parts = parts.concat([part])
		} else if (line.trim() !== "" && made.stray === "") {
			made.stray = line.trim()
		}
	}

	// Heard both its exit and the end of its stderr.
	function finish(made) {
		if (current !== made || made.code === null || made.said === null) {
			return
		}
		outcome = Accounts.checkOutcome(parts, made.code, made.stray !== "" ? made.stray : made.said)
		running = false
		current = null
		made.destroy()
	}

	Component {
		id: tool

		Process {
			id: self

			property var code: null
			property var said: null
			property string stray: ""
			property bool started: false

			stdout: SplitParser {}
			stderr: StdioCollector {
				waitForEnd: true
			}
			onStarted: started = true
			// A run that was stopped is gone once its process is.
			onExited: {
				if (root.current !== self) {
					self.destroy()
				}
			}
		}
	}
}
