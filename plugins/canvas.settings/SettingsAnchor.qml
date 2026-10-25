import Quickshell
import Quickshell.Wayland
import QtQuick
import WaylandCanvas.Ui
import "."

// The settings window's anchor on one output: a transparent sliver at the top
// centre, as high as the bar, that takes no input. The window opens from it
// when the settings action runs, in the normal view as in the overview
// (docs/intents/shell/settings.md).
PanelWindow {
	id: root

	property var api: null
	property var modelData: null

	screen: modelData
	anchors.top: true
	implicitWidth: 1
	implicitHeight: UiTheme.barHeight
	color: "transparent"
	exclusionMode: ExclusionMode.Ignore
	mask: Region {}

	WlrLayershell.namespace: "wayland-canvas-settings-anchor"
	WlrLayershell.layer: WlrLayer.Top
	WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

	Item {
		id: spot
		anchors.fill: parent
	}

	readonly property string outputName: screen ? screen.name : ""

	onOutputNameChanged: SettingsAnchors.add(outputName, spot)
	Component.onCompleted: SettingsAnchors.add(outputName, spot)
	Component.onDestruction: SettingsAnchors.remove(outputName, spot)
}
