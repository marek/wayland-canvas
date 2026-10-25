import QtQuick
import "."

// canvas.audio/media-previous: the active music player goes to the previous track.
Item {
	property var api: null

	function run(args) {
		AudioState.previousTrack()
	}
}
