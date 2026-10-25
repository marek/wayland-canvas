import QtQuick
import "."

// canvas.audio/mic-mute: the microphone muted, or not, the notice on screen.
Item {
	property var api: null

	function run(args) {
		AudioState.toggleMicMute(api)
	}
}
