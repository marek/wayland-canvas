import QtQuick
import WaylandCanvas.Ui
import "."

// Audio: the default sink, crossed out when muted. Left opens the panel
// (the manifest names it); the wheel steps the volume by 5 % and shows the
// level. AudioState holds the sink and its binding.
BarButton {
	id: root

	readonly property var sink: AudioState.sink
	readonly property bool muted: AudioState.muted

	icon: true
	text: muted ? "\ueee8" : sinkGlyph()

	onWheeled: function(notches) {
		AudioState.stepVolume(root.api, notches)
	}

	// The sink's own glyph, by how it describes itself.
	function sinkGlyph() {
		if (sink == null) {
			return "󰓃"
		}
		var blob = [sink.name, sink.description, sink.nickname].join(" ").toLowerCase()
		if (blob.indexOf("headphone") !== -1) {
			return "󰋋"
		}
		if (blob.indexOf("bluetooth") !== -1) {
			return "󰂯"
		}
		if (blob.indexOf("hdmi") !== -1 || blob.indexOf("display") !== -1) {
			return "󰍹"
		}
		return "󰓃"
	}
}
