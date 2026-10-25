import QtQuick
import "."

// canvas.audio/media-play-pause: the active music player plays or pauses.
Item {
	property var api: null

	function run(args) {
		AudioState.playPause()
	}
}
