import QtQuick
import WaylandCanvas.Ui

// One line of a check: a dot for whether the part passed (the accent), failed (the
// attention colour) or was not checked (muted), its label and what it found; a part that
// failed adds what to change on the machine.
Item {
	id: root

	required property var part // {label, ok, skipped, detail, fix}
	readonly property real labelWidth: 120

	width: parent ? parent.width : 0
	height: lines.implicitHeight + 4

	Rectangle {
		x: UiTheme.rowInset
		y: 2 + (first.implicitHeight - height) / 2
		width: 8
		height: 8
		radius: 4
		color: root.part.skipped ? UiTheme.muted
			: root.part.ok ? UiTheme.accent : UiTheme.attention
	}

	Column {
		id: lines
		x: 2 * UiTheme.rowInset + 8
		y: 2
		width: parent.width - x - UiTheme.rowInset

		Row {
			id: first
			width: parent.width
			spacing: UiTheme.panelSpacing

			PanelText {
				width: root.labelWidth
				elide: Text.ElideRight
				text: root.part.label
				color: root.part.ok || root.part.skipped ? UiTheme.text : UiTheme.attention
			}

			PanelText {
				width: parent.width - root.labelWidth - parent.spacing
				elide: Text.ElideRight
				dim: true
				text: root.part.detail
			}
		}

		PanelText {
			width: parent.width
			visible: root.part.fix !== ""
			wrapMode: Text.WordWrap
			font.pixelSize: UiTheme.fontSmall
			text: root.part.fix
		}
	}
}
