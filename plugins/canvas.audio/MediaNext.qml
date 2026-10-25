import QtQuick
import "."

// canvas.audio/media-next: the active music player goes to the next track.
Item {
	property var api: null

	function run(args) {
		AudioState.nextTrack()
	}
}
