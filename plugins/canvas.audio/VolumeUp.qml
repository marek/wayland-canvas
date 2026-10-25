import QtQuick
import "."

// canvas.audio/volume-up: the speakers' volume up one step, the level on screen.
Item {
	property var api: null

	function run(args) {
		AudioState.stepVolume(api, 1)
	}
}
