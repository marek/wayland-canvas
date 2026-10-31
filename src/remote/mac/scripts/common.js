ObjC.import('CoreGraphics')
ObjC.import('AppKit')
ObjC.import('ApplicationServices')

// A window off screen is a window when it is drawn and at least this many points wide and high:
// the helper windows and zero-size backing windows an app keeps are none.
const MIN_OFFSCREEN_POINTS = 40

// The windows `options` selects, front to back, with the desktop's own elements left out.
function windowInfo(options) {
	const raw = $.CGWindowListCopyWindowInfo(options | $.kCGWindowListExcludeDesktopElements, $.kCGNullWindowID)
	// the bridge hands the list back either as an object or as a bare reference
	try { return ObjC.deepUnwrap(ObjC.castRefToObject(raw)) } catch (e) { return ObjC.deepUnwrap(raw) }
}

// The on-screen windows.
function windows() {
	return windowInfo($.kCGWindowListOptionOnScreenOnly)
}

// The windows that are not in `onscreen`, the on-screen list, and may still be windows: ordinary
// ones, drawn, and big enough. They belong to a window minimized to the Dock, an app that is
// hidden or another Space.
function offscreenWindows(onscreen) {
	const shown = new Set(onscreen.map(w => w.kCGWindowNumber))
	return windowInfo($.kCGWindowListOptionAll).filter(w => !shown.has(w.kCGWindowNumber)
		&& w.kCGWindowLayer === 0 && w.kCGWindowAlpha > 0
		&& w.kCGWindowBounds.Width >= MIN_OFFSCREEN_POINTS && w.kCGWindowBounds.Height >= MIN_OFFSCREEN_POINTS)
}

// One line on standard output, written to the pipe itself: what the caller reads is never left
// to how osascript prints a script's result.
function emit(line) {
	$.NSFileHandle.fileHandleWithStandardOutput.writeData($(line + '\n').dataUsingEncoding($.NSUTF8StringEncoding))
}
