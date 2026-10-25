import QtQuick
import "."

// canvas.brightness/brightness-up: the backlight up one step, the level on screen.
Item {
	property var api: null

	function run(args) {
		BrightnessState.stepBy(api, 1)
	}
}
