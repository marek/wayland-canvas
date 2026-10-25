import WaylandCanvas.Ui

// The level card of one output; OnScreenLevel says what it shows and on
// which screen (docs/intents/shell/bar.md).
LevelOverlay {
	property var api: null
	property var modelData: null

	screen: modelData
}
