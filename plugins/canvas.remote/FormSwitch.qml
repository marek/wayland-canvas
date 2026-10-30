import QtQuick
import WaylandCanvas.Ui

// A label and an on/off switch on one row of the account form; the owner holds the value.
Item {
	id: root

	property string label: ""
	property bool checked: false
	signal toggled()

	height: UiTheme.rowHeight

	PanelText {
		x: UiTheme.rowInset
		width: parent.width - UiTheme.rowInset - toggle.width - 2 * UiTheme.rowInset
		height: parent.height
		verticalAlignment: Text.AlignVCenter
		elide: Text.ElideRight
		text: root.label
	}

	PanelSwitch {
		id: toggle
		anchors.right: parent.right
		anchors.rightMargin: UiTheme.rowInset
		anchors.verticalCenter: parent.verticalCenter
		checked: root.checked
		onToggled: root.toggled()
	}
}
