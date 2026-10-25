import Quickshell
import Quickshell.Io
import QtQuick

// Edits apply while the shell runs: a change to the config, a plugin's files
// or the shell's own reloads the whole shell. Quickshell watches only
// shell.qml, so one `wayland-canvas watch` over every root does the rest: it
// keeps a single inotify instance (a FileView per path would take one each,
// and the per-user limit is small) and prints the path of each change.
Item {
	id: root

	// One edit is several inotify events and a file written in place is seen
	// mid-write: the reload waits for a settle that each event re-arms.
	readonly property int settleMs: 200

	Timer {
		id: settle
		interval: root.settleMs
		onTriggered: {
			console.log("[plugins] the config or a plugin changed: reloading")
			Quickshell.reload(false)
		}
	}

	function request() {
		settle.restart()
	}

	// shell.json is left out of what is watched: ShellConfig has its own
	// watcher on it, which tells the host's writes from edits.
	property string configPath: ""

	// Told once the watcher's end has been logged: live reload is off, the
	// shell is not.
	property bool lostLogged: false

	function lost(exitCode) {
		if (lostLogged) {
			return
		}
		lostLogged = true
		console.warn("[plugins] the file watcher (wayland-canvas watch) stopped"
			+ (exitCode !== undefined ? " with exit code " + exitCode : "")
			+ ": edits no longer reload the shell")
	}

	Process {
		id: watcher
		stdout: SplitParser {
			onRead: function(path) {
				if (path !== root.configPath) {
					root.request()
				}
			}
		}
		stderr: SplitParser {
			onRead: function(line) { console.warn("[plugins] file watcher: " + line) }
		}
		onExited: function(exitCode) { root.lost(exitCode) }
		onRunningChanged: if (!running) {
			root.lost(undefined)
		}
	}

	// Once: every root, with all below it. The config's dir is not among
	// them: canvas.conf beside shell.json is rewritten on every settings
	// change and the shell never reads it, so watching that directory would
	// reload the shell, and close the settings window, each time.
	function watch(dirs) {
		watcher.command = ["wayland-canvas", "watch"].concat(dirs)
		watcher.running = true
	}
}
