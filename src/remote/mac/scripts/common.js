ObjC.import('CoreGraphics')
ObjC.import('AppKit')
ObjC.import('ApplicationServices')

// The on-screen windows, front to back, with the desktop's own elements left out.
function windows() {
	const raw = $.CGWindowListCopyWindowInfo($.kCGWindowListOptionOnScreenOnly | $.kCGWindowListExcludeDesktopElements, $.kCGNullWindowID)
	// the bridge hands the list back either as an object or as a bare reference
	try { return ObjC.deepUnwrap(ObjC.castRefToObject(raw)) } catch (e) { return ObjC.deepUnwrap(raw) }
}

// One line on standard output, written to the pipe itself: what the caller reads is never left
// to how osascript prints a script's result.
function emit(line) {
	$.NSFileHandle.fileHandleWithStandardOutput.writeData($(line + '\n').dataUsingEncoding($.NSUTF8StringEncoding))
}
