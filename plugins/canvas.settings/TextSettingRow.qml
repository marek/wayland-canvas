import QtQuick
import WaylandCanvas.Ui

// One text or number setting of canvas.conf: its name on the left and a field
// on the right, the setting's one line of help under them. Enter, or leaving
// the field, hands the text to `saved` once; a line the file or a write
// complained about shows in place of the help, in the attention colour.
Item {
	id: root

	property string label: ""
	property string help: ""
	property string value: "" // what the file holds
	property string fault: ""
	property bool numeric: false // whole numbers only
	signal saved(string text)

	// The text last handed to `saved`, until the file's value or a fault
	// answers: Enter and the focus leaving it right behind do not write twice.
	// null when nothing is out: an emptied field is a text like any other.
	property var sent: null
	onValueChanged: sent = null
	onFaultChanged: sent = null

	function commit() {
		if (root.numeric && field.text === "") {
			field.text = root.value // an emptied number is not a value: the file keeps its own
			return
		}
		if (field.text === root.value || field.text === root.sent) {
			return
		}
		root.sent = field.text
		root.saved(field.text)
	}

	readonly property real nameWidth: 140

	width: parent ? parent.width : 0
	height: UiTheme.rowHeight + UiTheme.detailHeight

	PanelText {
		id: name
		x: UiTheme.rowInset
		width: nameWidth
		height: UiTheme.rowHeight
		verticalAlignment: Text.AlignVCenter
		elide: Text.ElideRight
		text: root.label
		color: root.fault !== "" ? UiTheme.attention : UiTheme.text
	}

	PanelField {
		id: field
		anchors.left: name.right
		anchors.leftMargin: UiTheme.rowInset
		anchors.right: parent.right
		anchors.rightMargin: UiTheme.rowInset
		y: (UiTheme.rowHeight - height) / 2
		height: UiTheme.controlHeight
		text: root.value
		validator: root.numeric ? digits : null
		inputMethodHints: root.numeric ? Qt.ImhDigitsOnly : Qt.ImhNoPredictiveText
		onEditingFinished: root.commit()

		IntValidator {
			id: digits
			bottom: 0
		}
	}

	PanelText {
		x: UiTheme.rowInset
		y: UiTheme.rowHeight
		width: parent.width - 2 * UiTheme.rowInset
		height: UiTheme.detailHeight
		elide: Text.ElideRight
		color: root.fault !== "" ? UiTheme.attention : UiTheme.muted
		text: root.fault !== "" ? root.fault : root.help
	}
}
