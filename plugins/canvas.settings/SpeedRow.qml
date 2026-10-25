import QtQuick
import WaylandCanvas.Ui

// A pointer speed: the name and the number on one line, the setting's help
// under them and a slider below, slowest at the left. Dragging shows the
// number as it goes; the value is handed to `chose` once, as the press ends.
Column {
	id: root

	property string label: ""
	property string help: ""
	property int value: 0 // what the file holds
	property int from: -100
	property int to: 100
	property string fault: ""
	signal chose(int value)

	// The number on show: the slider's while it is dragged, else the file's.
	property int shown: value
	onValueChanged: shown = value

	function valueAt(position) {
		return Math.round(root.from + position * (root.to - root.from))
	}

	width: parent ? parent.width : 0

	PanelRow {
		label: root.label
		detail: root.fault !== "" ? root.fault : root.help
		marked: root.fault !== ""
		clickable: false

		PanelText {
			text: root.shown
		}
	}

	PanelSlider {
		value: (root.value - root.from) / (root.to - root.from)
		onMoved: function(position) { root.shown = root.valueAt(position) }
		onCommitted: function(position) { root.chose(root.valueAt(position)) }
	}
}
