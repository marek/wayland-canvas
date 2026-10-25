import QtQuick
import "."

// canvas.brightness/brightness-down: the backlight down one step, the level on screen.
Item {
	property var api: null

	function run(args) {
		BrightnessState.stepBy(api, -1)
	}
}
