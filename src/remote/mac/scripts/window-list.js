const POLL_SECONDS = 0.25
// A bare newline breaks a silence this long. The script has read its input to the end, so a
// write to the closed connection is the only way it learns the session is gone: it ends there.
const QUIET_SECONDS = 2
// The levels loginwindow and the Window Server's shield cover a locked screen with.
const LOCK_LAYER = 2000

const bundles = {}
const regulars = {}

// The bundle identifier of the app behind `pid`, remembered while the pid keeps its app.
function bundleOf(pid, app) {
	const known = bundles[pid]
	if (known !== undefined && known.app === app) {
		return known.bundle
	}
	let bundle = ''
	try {
		bundle = ObjC.unwrap($.NSRunningApplication.runningApplicationWithProcessIdentifier(pid).bundleIdentifier) || ''
	} catch (e) {
		// a process that is no application, the Window Server for one, has no record
	}
	bundles[pid] = {app: app, bundle: bundle}
	return bundle
}

// Whether the app behind `pid` is a regular one, with a Dock icon and a menu bar (activation
// policy 0), remembered while the pid keeps its app.
function isRegular(pid, app) {
	const known = regulars[pid]
	if (known !== undefined && known.app === app) {
		return known.regular
	}
	let regular = false
	try {
		regular = $.NSRunningApplication.runningApplicationWithProcessIdentifier(pid).activationPolicy === 0
	} catch (e) {
		// a process that is no application has no policy
	}
	regulars[pid] = {app: app, regular: regular}
	return regular
}

// The displays in points, the first screen the main one. NSScreen's origin is the main display's
// bottom left and the windows' is its top left, so y is turned over.
function displays() {
	const screens = $.NSScreen.screens
	if (screens.count === 0) {
		return []
	}
	const top = screens.objectAtIndex(0).frame.size.height
	const list = []
	for (let i = 0; i < screens.count; i++) {
		const screen = screens.objectAtIndex(i)
		const frame = screen.frame
		list.push({
			id: i + 1,
			x: frame.origin.x,
			y: top - frame.origin.y - frame.size.height,
			width: frame.size.width,
			height: frame.size.height,
			scale: screen.backingScaleFactor,
			main: i === 0,
		})
	}
	return list
}

// The session says so when the screen is locked or another user has the console; when it does
// not, a window above the lock layer that covers a display does, as the lock screen's shield does.
// The indicator macOS shows while a viewer watches is above that layer too, and covers nothing.
function locked(list, screens) {
	let session = null
	try { session = ObjC.deepUnwrap(ObjC.castRefToObject($.CGSessionCopyCurrentDictionary())) } catch (e) { }
	if (session && (session.CGSSessionScreenIsLocked === true || session.kCGSSessionOnConsoleKey === false)) {
		return true
	}
	return list.some(w => w.kCGWindowLayer >= LOCK_LAYER && screens.some(screen => covers(w.kCGWindowBounds, screen)))
}

// Whether `bounds` holds all of `screen`, to within a point.
function covers(bounds, screen) {
	return bounds.X <= screen.x + 1 && bounds.Y <= screen.y + 1
		&& bounds.X + bounds.Width >= screen.x + screen.width - 1
		&& bounds.Y + bounds.Height >= screen.y + screen.height - 1
}

// One window of the list; `onscreen` says which of the two lists it came from.
function entry(w, onscreen) {
	return {
		id: w.kCGWindowNumber,
		pid: w.kCGWindowOwnerPID,
		app: w.kCGWindowOwnerName || '',
		bundle: bundleOf(w.kCGWindowOwnerPID, w.kCGWindowOwnerName || ''),
		title: w.kCGWindowName || '',
		x: w.kCGWindowBounds.X,
		y: w.kCGWindowBounds.Y,
		width: w.kCGWindowBounds.Width,
		height: w.kCGWindowBounds.Height,
		layer: w.kCGWindowLayer,
		onscreen: onscreen,
	}
}

// The on-screen windows front to back, then those off screen. Which of the latter are windows is
// told by their level, alpha and size (offscreenWindows) and by their app being a regular one.
function read() {
	const onscreen = windows()
	// a window that is not drawn at all is none
	const list = onscreen.filter(w => w.kCGWindowAlpha > 0)
	const away = offscreenWindows(onscreen).filter(w => isRegular(w.kCGWindowOwnerPID, w.kCGWindowOwnerName || ''))
	const screens = displays()
	return {
		displays: screens,
		windows: list.map(w => entry(w, true)).concat(away.map(w => entry(w, false))),
		locked: locked(list, screens),
	}
}

function run() {
	let last = ''
	let quiet = 0
	for (;;) {
		const line = JSON.stringify(read())
		if (line !== last) {
			emit(line)
			last = line
			quiet = 0
		} else if (quiet >= QUIET_SECONDS) {
			emit('')
			quiet = 0
		}
		delay(POLL_SECONDS)
		quiet += POLL_SECONDS
	}
}
