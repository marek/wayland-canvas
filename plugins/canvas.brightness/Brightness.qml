import Quickshell
import QtQuick
import WaylandCanvas.Ui
import "."

// Brightness: the display glyph; the wheel steps the backlight by 5 % and shows
// the level, a left click opens the slider panel (the manifest names it).
// Hidden without a controllable backlight; BrightnessState holds the one
// value all bars share, and reads it again while a widget is on screen.
BarButton {
	id: root

	icon: true
	visible: BrightnessState.hasBacklight
	// The glyph shows whether several monitors are connected; the backlight
	// it steers is the one value either way.
	text: Quickshell.screens.length > 1 ? "󰍺" : "󰍹"

	onWheeled: function(notches) {
		BrightnessState.stepBy(root.api, notches)
	}

	onVisibleChanged: BrightnessState.watch(visible)
	Component.onCompleted: if (visible) BrightnessState.watch(true)
	Component.onDestruction: if (visible) BrightnessState.watch(false)
}
