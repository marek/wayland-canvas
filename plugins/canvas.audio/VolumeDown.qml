import QtQuick
import "."

// canvas.audio/volume-down: the speakers' volume down one step, the level on screen.
Item {
	property var api: null

	function run(args) {
		AudioState.stepVolume(api, -1)
	}
}
