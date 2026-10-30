import QtQuick
import Quickshell.Io
import "accounts.js" as Accounts

// The accounts' passwords in the Secret Service, through secret-tool: the item the
// session reads by its two attributes (docs/intents/apps/remote-desktops.md). The
// password goes in on stdin and is never in an argument or the environment; this
// component and the form's field are the only places the page holds it.
Item {
	id: root

	// `done(message)`, once the run ended: "" when the keyring took it, else the sentence
	// the page says.
	function store(id, label, password, done) {
		run(["secret-tool", "store", "--label=" + label, "application", Accounts.program,
			"account", id], password, Accounts.keyringFault, done)
	}

	function clear(id, done) {
		run(["secret-tool", "clear", "application", Accounts.program, "account", id], null,
			Accounts.clearFault, done)
	}

	// One process per call, so two never share a run; it ends when both its exit and its
	// stderr have been heard.
	function run(command, stdin, fault, done) {
		var made = tool.createObject(root, {command: command, secret: stdin})
		var finish = function() {
			if (made.code === null || made.complaint === null) {
				return
			}
			var message = made.code === 0 ? "" : fault(made.complaint, made.started)
			made.destroy()
			done(message)
		}
		made.exited.connect(function(code) {
			made.code = code
			finish()
		})
		made.stderr.streamFinished.connect(function() {
			made.complaint = made.stderr.text
			finish()
		})
		// A tool that is not there never starts, and never exits.
		made.runningChanged.connect(function() {
			if (!made.running && !made.started && made.code === null) {
				made.code = 127
				made.complaint = ""
				finish()
			}
		})
		made.running = true
	}

	Component {
		id: tool

		Process {
			property var secret: null
			property var code: null
			property var complaint: null
			property bool started: false

			stdinEnabled: secret !== null
			stderr: StdioCollector {
				waitForEnd: true
			}
			// The password is written once; clearing it closes the pipe behind it, and
			// secret-tool reads to the end of its input.
			onStarted: {
				started = true
				if (secret !== null) {
					write(secret)
					secret = null
				}
			}
		}
	}
}
