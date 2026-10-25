import Quickshell
import Quickshell.Wayland
import QtQuick
import "."

// The on-screen level: a small card low and centred on an output with a glyph
// and a bar (or a line of text), shown for a moment whenever OnScreenLevel is
// asked and only on the screen it names. It takes no input and no keyboard
// (docs/intents/shell/bar.md). The window is made for one screen
// (`screen`), a plugin surface per output.
PanelWindow {
	id: root

	// How long the card stays after the last ask, and how far above the
	// output's bottom edge it sits.
	readonly property int stayMs: 1600
	readonly property int liftPx: 72

	readonly property string outputName: screen ? screen.name : ""
	property bool shown: false

	Connections {
		target: OnScreenLevel
		function onSerialChanged() {
			root.shown = OnScreenLevel.output === "" || OnScreenLevel.output === root.outputName
			if (root.shown) {
				hold.restart()
			} else {
				hold.stop()
			}
		}
	}

	Timer {
		id: hold
		interval: root.stayMs
		onTriggered: root.shown = false
	}

	visible: shown || card.opacity > 0
	implicitWidth: card.width
	implicitHeight: card.height
	color: "transparent"
	exclusionMode: ExclusionMode.Ignore
	// Clicks fall through the whole card.
	mask: Region {}

	WlrLayershell.namespace: "wayland-canvas-level"
	WlrLayershell.layer: WlrLayer.Overlay
	WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

	anchors.bottom: true
	margins.bottom: root.liftPx

	Rectangle {
		id: card

		readonly property bool bar: OnScreenLevel.fraction >= 0
		readonly property color ink: OnScreenLevel.off ? UiTheme.muted : UiTheme.text

		width: 260
		height: UiTheme.heroHeight
		radius: UiTheme.radius
		color: UiTheme.panel
		border.width: 1
		border.color: UiTheme.border
		opacity: root.shown ? 1 : 0
		Behavior on opacity { NumberAnimation { duration: 140 } }

		Text {
			id: glyph
			x: UiTheme.panelPadding
			width: UiTheme.heroIcon
			height: parent.height
			text: OnScreenLevel.glyph
			color: card.ink
			font {
				family: UiTheme.fontFamily
				pixelSize: UiTheme.fontTitle + 7
			}
			renderType: Text.NativeRendering
			horizontalAlignment: Text.AlignHCenter
			verticalAlignment: Text.AlignVCenter
		}

		// The bar: a track and the share of it filled.
		Rectangle {
			visible: card.bar
			x: glyph.x + glyph.width + UiTheme.panelSpacing
			width: figure.x - UiTheme.panelSpacing - x
			height: 6
			anchors.verticalCenter: parent.verticalCenter
			radius: height / 2
			color: UiTheme.track

			Rectangle {
				width: parent.width * Math.max(0, Math.min(1, OnScreenLevel.fraction))
				height: parent.height
				radius: parent.radius
				color: OnScreenLevel.off ? UiTheme.muted : UiTheme.accent
			}
		}

		// The figure beside the bar.
		Text {
			id: figure
			visible: card.bar
			x: parent.width - width - UiTheme.panelPadding
			width: 44
			height: parent.height
			text: Math.round(OnScreenLevel.fraction * 100) + " %"
			color: card.ink
			font {
				family: UiTheme.fontFamily
				pixelSize: UiTheme.fontBody
			}
			renderType: Text.NativeRendering
			horizontalAlignment: Text.AlignRight
			verticalAlignment: Text.AlignVCenter
		}

		// A level with no bar says it in words.
		Text {
			visible: !card.bar
			x: glyph.x + glyph.width + UiTheme.panelSpacing
			width: parent.width - x - UiTheme.panelPadding
			height: parent.height
			text: OnScreenLevel.label
			elide: Text.ElideRight
			color: card.ink
			font {
				family: UiTheme.fontFamily
				pixelSize: UiTheme.fontBody
			}
			renderType: Text.NativeRendering
			verticalAlignment: Text.AlignVCenter
		}
	}
}
