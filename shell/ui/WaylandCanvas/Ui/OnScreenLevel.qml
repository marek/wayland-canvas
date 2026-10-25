pragma Singleton

import QtQuick

// The level the shell last showed on screen: what the volume, mute and
// brightness changes ask for and the overlay (LevelOverlay) draws, one
// shared by every plugin that has a level to show
// (docs/intents/shell/bar.md). `show` asks the compositor which screen the
// cursor is on, so the level appears where the user looks.
QtObject {
	id: root

	// What the overlay draws: a glyph, how full the bar is (0 to 1, or -1
	// for a level with no bar), a line of text for a level with no bar, and
	// whether the thing is off (muted), which greys the bar.
	property string glyph: ""
	property real fraction: -1
	property string label: ""
	property bool off: false
	// The screen it shows on: the one the cursor was on, or "" for every
	// screen when the compositor names none.
	property string output: ""
	// Counts the asks; an overlay restarts its time on every one.
	property int serial: 0

	// Shows a level: {glyph, fraction, label, off}, on the screen under the
	// cursor. The callback lives here, not in the caller: an action is
	// destroyed as soon as its `run` returns.
	function show(api, level) {
		api.compositor.call("state", undefined, function(state, error) {
			var cursor = state != null && state.cursor != null ? state.cursor : null
			root.glyph = level.glyph || ""
			root.fraction = level.fraction === undefined ? -1 : level.fraction
			root.label = level.label || ""
			root.off = level.off === true
			root.output = cursor != null && cursor.output ? String(cursor.output) : ""
			root.serial++
		})
	}
}
