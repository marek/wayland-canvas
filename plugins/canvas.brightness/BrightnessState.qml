pragma Singleton

import Quickshell.Io
import QtQuick
import WaylandCanvas.Ui

// The backlight, as the brightness widget on every bar and the slider panel
// share it: one value however many bars there are, and the brightnessctl
// plumbing that reads and sets it. Something else may change the backlight
// (a key of the firmware, another tool), so it is read again when the panel
// opens, when a brightness action runs and, slowly, while the panel is open
// (docs/intents/shell/bar.md); with no panel open nothing reads it, as an
// idle shell runs no process.
Item {
	id: root

	property int percent: 0
	property bool hasBacklight: false

	// How often a watched backlight is read again.
	readonly property int refreshMs: 5000
	// One step of the wheel and the brightness keys, in percent.
	readonly property int step: 5

	// How many panels are open now: the slow read runs while there is one.
	property int watchers: 0

	// The api of the latest step, whose level is shown once the new backlight
	// is known (`levelDue`), and the steps asked while one was in flight.
	property var stepApi: null
	property bool levelDue: false
	property int queued: 0

	Process {
		id: readBrightness
		command: ["brightnessctl", "--class=backlight", "-m", "info"]
		stdout: StdioCollector {
			waitForEnd: true
			onStreamFinished: root.parse(text)
		}
		onExited: function(exitCode) {
			root.hasBacklight = exitCode === 0
		}
	}

	Process {
		id: setBrightness
		stdout: StdioCollector {
			waitForEnd: true
			onStreamFinished: root.changed(text)
		}
		onExited: {
			if (root.queued !== 0) {
				var notches = root.queued
				root.queued = 0
				root.stepBy(root.stepApi, notches)
			}
		}
	}

	Timer {
		interval: root.refreshMs
		repeat: true
		running: root.watchers > 0
		onTriggered: root.refresh()
	}

	Component.onCompleted: refresh()

	// Reads the backlight as it is now. A change in flight is its own
	// answer, so a read does not race it.
	function refresh() {
		if (!readBrightness.running && !setBrightness.running) {
			readBrightness.running = true
		}
	}

	// A panel opened (or closed): the slow read follows.
	function watch(on) {
		watchers = Math.max(0, watchers + (on ? 1 : -1))
	}

	// Runs brightnessctl's `set` with `amount`. -m makes it answer in the
	// line `parse` reads; --min-value=1: the screen never blacks out entirely.
	function set(amount) {
		setBrightness.command = ["brightnessctl", "--class=backlight", "-m",
			"--min-value=1", "set", amount]
		setBrightness.running = true
	}

	// A change from the slider, to `pct`.
	function apply(pct) {
		if (!hasBacklight) {
			return
		}
		set(Math.max(1, Math.min(100, Math.round(pct))) + "%")
	}

	// `notches` steps up (positive) or down from the wheel or the brightness
	// keys. brightnessctl steps from the backlight as it is, not from the
	// last value read; the level shows where it landed.
	function stepBy(api, notches) {
		if (!hasBacklight) {
			refresh() // the backlight may have come since the last read
			return
		}
		if (notches === 0) {
			return
		}
		stepApi = api
		levelDue = true
		if (setBrightness.running) {
			queued += notches
			return
		}
		set(Math.abs(notches) * step + "%" + (notches > 0 ? "+" : "-"))
	}

	// What `set` answered: the backlight as it is now, and the level of a
	// step that asked for one.
	function changed(raw) {
		parse(raw)
		if (levelDue) {
			levelDue = false
			OnScreenLevel.show(stepApi, {
				glyph: "󰃠",
				fraction: percent / 100,
			})
		}
	}

	// brightnessctl -m prints one line per backlight:
	// name,class,current,PCT%,max.
	function parse(raw) {
		var first = String(raw || "").split("\n")[0]
		var match = first.match(/(\d+)%/)
		if (match) {
			percent = Number(match[1])
			hasBacklight = true
		}
	}
}
