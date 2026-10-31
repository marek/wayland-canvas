import Quickshell
import Quickshell.Wayland
import QtQuick
import WaylandCanvas.Ui
import "."

// The settings window's anchor on one output: a transparent strip along the top
// edge, as high as the bar, that takes no input, with a one-pixel spot at its
// middle. The card is placed by where the spot is in the anchor's own window,
// so the window spans the output and the spot is the output's centre. The
// window opens from it when the settings action runs, in the normal view as in
// the overview (docs/intents/shell/settings.md).
PanelWindow {
	id: root

	property var api: null
	property var modelData: null

	screen: modelData
	anchors {
		top: true
		left: true
		right: true
	}
	implicitHeight: UiTheme.barHeight
	color: "transparent"
	exclusionMode: ExclusionMode.Ignore
	mask: Region {}

	WlrLayershell.namespace: "wayland-canvas-settings-anchor"
	WlrLayershell.layer: WlrLayer.Top
	WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

	Item {
		id: spot
		anchors.horizontalCenter: parent.horizontalCenter
		width: 1
		height: parent.height
	}

	readonly property string outputName: screen ? screen.name : ""

	onOutputNameChanged: SettingsAnchors.add(outputName, spot)
	Component.onCompleted: SettingsAnchors.add(outputName, spot)
	Component.onDestruction: SettingsAnchors.remove(outputName, spot)
}
