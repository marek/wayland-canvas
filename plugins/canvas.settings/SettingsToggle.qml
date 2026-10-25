import QtQuick
import "."

// canvas.settings/toggle: the settings window opens, or closes when it is open.
Item {
	property var api: null

	function run(args) {
		SettingsAnchors.toggle(api)
	}
}
