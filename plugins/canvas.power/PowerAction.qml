import Quickshell.Io
import QtQuick
import WaylandCanvas.Ui

// A session row of the power panel. `confirm` rows ask before they act: a click
// turns the row into the question with Cancel and a confirming button for a
// few seconds (it turns back by itself, and when the panel closes). It runs
// either a command (`command`, systemctl's) or a compositor method
// (`method`, called with `params`), and when that fails the row says why -
// the exit code and what the command wrote - under its label.
PanelRow {
	id: root

	property var api: null
	property string title: ""
	property string question: ""
	property string verb: ""        // the confirming button
	property bool confirm: true
	property var command: []
	property string method: ""
	property var params: undefined  // what the method is called with
	property bool shown: true       // the panel is open

	property bool asking: false
	property string failure: ""

	// How long the question waits for an answer.
	readonly property int askMs: 6000

	label: asking ? question : title
	detail: failure
	marked: asking || failure !== ""
	clickable: !asking

	onShownChanged: if (!shown) {
		asking = false
	}
	onAskingChanged: asking ? ask.restart() : ask.stop()

	Timer {
		id: ask
		interval: root.askMs
		onTriggered: root.asking = false
	}

	onClicked: {
		if (confirm) {
			asking = true
		} else {
			run()
		}
	}

	function run() {
		asking = false
		failure = ""
		if (method !== "") {
			api.compositor.call(method, params, function(result, error) {
				if (error !== null && error !== undefined) {
					root.failure = String(error)
				}
			})
			return
		}
		proc.exitCode = 0
		proc.running = true
	}

	Process {
		id: proc

		property int exitCode: 0

		command: root.command
		stderr: StdioCollector {
			id: err
			waitForEnd: true
			onStreamFinished: proc.report()
		}
		onExited: function(code) {
			proc.exitCode = code
			proc.report()
		}

		// Both the exit and the end of stderr are in before the row speaks.
		function report() {
			if (running || exitCode === 0) {
				return
			}
			var why = String(err.text).trim().split("\n")[0]
			root.failure = root.command[0] + " " + root.command.slice(1).join(" ")
				+ " failed (" + exitCode + ")" + (why !== "" ? ": " + why : "")
		}
	}

	PanelButton {
		visible: root.asking
		kind: "outline"
		text: "Cancel"
		onClicked: root.asking = false
	}

	PanelButton {
		visible: root.asking
		kind: "primary"
		text: root.verb
		onClicked: root.run()
	}
}
