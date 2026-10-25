import QtQuick
import "."

// canvas.audio/volume-mute: the speakers muted, or not, the level on screen.
Item {
	property var api: null

	function run(args) {
		AudioState.toggleMute(api)
	}
}
