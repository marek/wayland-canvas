import QtQuick
import WaylandCanvas.Ui

// A label and a text field on one row of the account form. The owner binds `text` to
// the draft and takes the typing from `edited`; Enter is `accepted`.
Item {
	id: root

	property string label: ""
	property alias text: field.text
	property alias placeholder: field.placeholderText
	property alias password: field.password
	readonly property real labelWidth: 76
	signal edited(string text)
	signal accepted()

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

	PanelField {
		id: field
		anchors.left: name.right
		anchors.right: parent.right
		anchors.rightMargin: UiTheme.rowInset
		anchors.verticalCenter: parent.verticalCenter
		height: UiTheme.controlHeight
		inputMethodHints: Qt.ImhNoPredictiveText
		onTextEdited: root.edited(text)
		onAccepted: root.accepted()
	}
}
