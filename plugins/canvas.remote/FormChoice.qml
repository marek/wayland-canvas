import QtQuick
import WaylandCanvas.Ui

// A label and one pill per choice on one row of the account form: the owner holds the
// value, lights the pill whose id is `current` and hears a click as `chosen`.
Item {
	id: root

	property string label: ""
	property var choices: [] // {id, label}
	property string current: ""
	readonly property real labelWidth: 76
	// A pill is an equal share of the row, and never wider than its text wants.
	readonly property real pillWidth: Math.min(132,
		(pills.width - (choices.length - 1) * pills.spacing) / Math.max(choices.length, 1))
	signal chosen(string id)

	height: UiTheme.rowHeight

	PanelText {
		id: name
		x: UiTheme.rowInset
		width: root.labelWidth
		height: parent.height
		verticalAlignment: Text.AlignVCenter
		elide: Text.ElideRight
		text: root.label
	}

	Row {
		id: pills
		anchors.left: name.right
		anchors.right: parent.right
		anchors.rightMargin: UiTheme.rowInset
		anchors.verticalCenter: parent.verticalCenter
		spacing: UiTheme.panelSpacing

		Repeater {
			model: root.choices

			PanelPill {
				required property var modelData

				width: root.pillWidth
				text: modelData.label
				active: modelData.id === root.current
				chosen: active
				onClicked: root.chosen(modelData.id)
			}
		}
	}
}
