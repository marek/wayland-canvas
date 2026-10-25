pragma Singleton

import QtQuick

// Where the settings window hangs from when no toolbar button opened it: one
// anchor per output (SettingsAnchor), and the toggle that opens the window on
// the output the cursor is on (docs/intents/shell/settings.md). The ask lives
// here, not in the action: an action is destroyed as soon as its `run`
// returns, and the compositor's answer comes later.
QtObject {
	id: root

	readonly property string panel: "canvas.settings/settings"

	// Output name -> the item the window hangs from.
	property var spots: ({})

	function add(output, spot) {
		var next = Object.assign({}, spots)
		next[output] = spot
		spots = next
	}

	function remove(output, spot) {
		if (spots[output] !== spot) {
			return
		}
		var next = Object.assign({}, spots)
		delete next[output]
		spots = next
	}

	// Closes the window when it is open, else opens it under the top edge of
	// the output the cursor is on (the only one there is, when the compositor
	// names none).
	function toggle(api) {
		if (api.panels.openName === panel) {
			api.panels.close()
			return
		}
		api.compositor.call("state", undefined, function(state, error) {
			var cursor = state != null && state.cursor != null ? state.cursor : null
			var name = cursor != null && cursor.output ? String(cursor.output) : ""
			var spot = root.spots[name]
			if (spot === undefined) {
				var names = Object.keys(root.spots)
				spot = names.length > 0 ? root.spots[names[0]] : undefined
			}
			if (spot !== undefined) {
				api.panels.open(root.panel, spot)
			}
		})
	}
}
