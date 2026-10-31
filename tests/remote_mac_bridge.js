.pragma library

// A model of the Mac the scripts of src/remote/mac/scripts/ run on: the window list, each app's
// accessibility windows and the few AppKit calls the scripts make, behind the globals JXA gives a
// script ($, ObjC, Ref, delay). `mac` makes one from a description, `execute` runs a script's
// parts against it and gives the line the script answered.
//
// A window is {id, pid, app, title, x, y, width, height} and may add:
//   layer (0), alpha (1)       what the window list says
//   minimized (false)          in the Dock: not on screen
//   accessible (true)          whether its app's accessibility lists it; helper windows are not
//   axTitle (title)            the title accessibility reports
//   axFrame ({x, y, width, height})  where accessibility says it is, when that is not its bounds
//   noNumber (false)           the private call that numbers an accessibility window fails for it
//   noCloseButton (false), closeRefused (false), sizeRefused (false)
// Windows are listed front to back. The description may also hold:
//   apps ({pid: {hidden}})     an app that is hidden has no window on screen
//   axOrder ([id])             the order of every app's accessibility windows (the list's order)
//   trusted (true)             Accessibility is granted
//   windowNumberCall (true)    the private call exists on this Mac
//   frames (true)              AXValueGetValue works
//   session ({kCGSSessionOnConsoleKey: true})  what CGSessionCopyCurrentDictionary gives; null for none
//   displays ([1680×1050 at 2x])  {x, y, width, height, scale} in points from the main display's top
//                              left, the first the main one; the default is the test Mac's
//   polls (none)               how many of the script's waits return before it is stopped, for a
//                              script that polls for ever

const AX_OK = 0
const AX_REFUSED = -25204
const AX_NO_VALUE = -25212
const AX_UNSUPPORTED = -25205

const LIST_ON_SCREEN_ONLY = 1
const LIST_EXCLUDE_DESKTOP = 16

const POINT_TYPE = 1
const SIZE_TYPE = 2

// What a wait throws once the model's polls are spent; `execute` takes it as the script's end.
const STOP = {}

function mac(description) {
	const model = {
		windows: [],
		apps: description.apps || {},
		axOrder: description.axOrder || null,
		trusted: description.trusted !== false,
		windowNumberCall: description.windowNumberCall !== false,
		frames: description.frames !== false,
		session: description.session === undefined ? {kCGSSessionOnConsoleKey: true} : description.session,
		displays: description.displays || [{x: 0, y: 0, width: 1680, height: 1050, scale: 2}],
		polls: description.polls === undefined ? null : description.polls,
		// what the scripts did
		closed: [],
		sizes: {},
		raised: [],
		unminimized: [],
		activated: [],
		unhidden: [],
		frontmost: [],
		lines: [],
	}
	for (const given of description.windows) {
		const window = {layer: 0, alpha: 1, minimized: false, accessible: true, noNumber: false,
			noCloseButton: false, closeRefused: false, sizeRefused: false, app: 'App'}
		for (const key in given) {
			window[key] = given[key]
		}
		model.windows.push(window)
	}
	return model
}

function appOf(model, pid) {
	if (model.apps[pid] === undefined) {
		model.apps[pid] = {hidden: false}
	}
	return model.apps[pid]
}

function onScreen(model, window) {
	return !window.minimized && !appOf(model, window.pid).hidden
}

// The window list as CGWindowListCopyWindowInfo gives it: on-screen windows front to back, then,
// unless only those are asked for, the others.
function windowInfo(model, options) {
	const shown = model.windows.filter(window => onScreen(model, window))
	const away = model.windows.filter(window => !onScreen(model, window))
	const chosen = options & LIST_ON_SCREEN_ONLY ? shown : shown.concat(away)
	return chosen.map(window => ({
		kCGWindowNumber: window.id,
		kCGWindowOwnerPID: window.pid,
		kCGWindowOwnerName: window.app,
		kCGWindowName: window.title === undefined ? undefined : window.title,
		kCGWindowLayer: window.layer,
		kCGWindowAlpha: window.alpha,
		kCGWindowBounds: {X: window.x, Y: window.y, Width: window.width, Height: window.height},
	}))
}

function axFrame(window) {
	return window.axFrame || {x: window.x, y: window.y, width: window.width, height: window.height}
}

// An Objective-C object as the bridge hands one over: a string has `js`.
function box(value) {
	return {
		value: value,
		js: typeof value === 'string' ? value : undefined,
		dataUsingEncoding: () => ({text: value}),
	}
}

// The accessibility windows of an app in the order accessibility gives them, as an NSArray.
function axWindows(model, pid) {
	const own = model.windows.filter(window => window.pid === pid && window.accessible)
	const ordered = model.axOrder === null ? own
		: model.axOrder.map(id => own.find(window => window.id === id)).filter(window => window !== undefined)
	const elements = ordered.map(window => ({kind: 'window', window: window}))
	return {count: elements.length, objectAtIndex: index => elements[index]}
}

function copyAttribute(model, element, name, ref) {
	if (element.kind === 'app' && name === 'AXWindows') {
		ref[0] = axWindows(model, element.pid)
		return AX_OK
	}
	if (element.kind !== 'window') {
		return AX_UNSUPPORTED
	}
	const window = element.window
	const frame = axFrame(window)
	switch (name) {
	case 'AXTitle':
		ref[0] = box(window.axTitle === undefined ? window.title || '' : window.axTitle)
		return AX_OK
	case 'AXMinimized':
		ref[0] = box(window.minimized)
		return AX_OK
	case 'AXCloseButton':
		if (window.noCloseButton) {
			return AX_NO_VALUE
		}
		ref[0] = {kind: 'close', window: window}
		return AX_OK
	case 'AXPosition':
		ref[0] = {axValue: POINT_TYPE, x: frame.x, y: frame.y}
		return AX_OK
	case 'AXSize':
		ref[0] = {axValue: SIZE_TYPE, width: frame.width, height: frame.height}
		return AX_OK
	}
	return AX_UNSUPPORTED
}

function performAction(model, element, action) {
	if (element.kind === 'close' && action === 'AXPress') {
		if (element.window.closeRefused) {
			return AX_REFUSED
		}
		model.closed.push(element.window.id)
		model.windows = model.windows.filter(window => window !== element.window)
		return AX_OK
	}
	if (element.kind === 'window' && action === 'AXRaise') {
		model.raised.push(element.window.id)
		return AX_OK
	}
	return AX_UNSUPPORTED
}

function setAttribute(model, element, name, value) {
	if (element.kind === 'window' && name === 'AXSize') {
		if (element.window.sizeRefused) {
			return AX_UNSUPPORTED
		}
		model.sizes[element.window.id] = {width: value.width, height: value.height}
		return AX_OK
	}
	if (element.kind === 'window' && name === 'AXMinimized') {
		if (value.value === false) {
			element.window.minimized = false
			model.unminimized.push(element.window.id)
		}
		return AX_OK
	}
	if (element.kind === 'app' && name === 'AXFrontmost') {
		model.frontmost.push(element.pid)
		return AX_OK
	}
	return AX_UNSUPPORTED
}

function runningApp(model, pid) {
	const app = appOf(model, pid)
	return {
		get isHidden() { return app.hidden },
		// a method without arguments runs when the property is read
		get unhide() {
			app.hidden = false
			model.unhidden.push(pid)
			return true
		},
		activateWithOptions: () => {
			model.activated.push(pid)
			return true
		},
	}
}

// The displays as NSScreen gives them: frames in points from the main display's bottom left.
function screens(model) {
	const top = model.displays.length === 0 ? 0 : model.displays[0].height
	const list = model.displays.map(display => ({
		frame: {origin: {x: display.x, y: top - display.y - display.height},
			size: {width: display.width, height: display.height}},
		backingScaleFactor: display.scale,
	}))
	return {count: list.length, objectAtIndex: index => list[index]}
}

// What a script sees of the Mac: `$` and the rest of JXA's globals.
function bridge(model) {
	const dollar = text => box(text)
	dollar.kCGWindowListOptionOnScreenOnly = LIST_ON_SCREEN_ONLY
	dollar.kCGWindowListOptionAll = 0
	dollar.kCGWindowListExcludeDesktopElements = LIST_EXCLUDE_DESKTOP
	dollar.kCGNullWindowID = 0
	dollar.NSUTF8StringEncoding = 4
	dollar.CGWindowListCopyWindowInfo = options => windowInfo(model, options)
	dollar.CGSessionCopyCurrentDictionary = () => model.session
	dollar.NSScreen = {get screens() { return screens(model) }}
	dollar.NSFileHandle = {
		fileHandleWithStandardOutput: {writeData: data => { model.lines.push(data.text) }},
	}
	dollar.NSNumber = {numberWithBool: flag => box(flag)}
	dollar.NSRunningApplication = {
		runningApplicationWithProcessIdentifier: pid => runningApp(model, pid),
	}
	dollar.CGPointMake = (x, y) => ({x: x, y: y})
	dollar.CGSizeMake = (width, height) => ({width: width, height: height})
	dollar.AXIsProcessTrusted = () => model.trusted
	dollar.AXUIElementCreateApplication = pid => ({kind: 'app', pid: pid})
	dollar.AXUIElementCopyAttributeValue = (element, name, ref) => copyAttribute(model, element, name.value, ref)
	dollar.AXUIElementPerformAction = (element, action) => performAction(model, element, action.value)
	dollar.AXUIElementSetAttributeValue = (element, name, value) => setAttribute(model, element, name.value, value)
	dollar.AXValueCreate = (type, ref) => ({axValue: type, width: ref[0].width, height: ref[0].height})

	const known = {
		_AXUIElementGetWindow: (element, ref) => {
			if (element.kind !== 'window' || element.window.noNumber) {
				return AX_UNSUPPORTED
			}
			ref[0] = element.window.id
			return AX_OK
		},
		AXValueGetValue: (value, type, ref) => {
			if (!model.frames || value.axValue !== type) {
				return false
			}
			ref[0] = type === POINT_TYPE ? {x: value.x, y: value.y} : {width: value.width, height: value.height}
			return true
		},
		AXValueCreate: dollar.AXValueCreate,
	}
	const objc = {
		import: () => {},
		// a function the Mac has not got fails here, as dlsym's miss does
		bindFunction: name => {
			if (name === '_AXUIElementGetWindow' && !model.windowNumberCall) {
				throw new Error('no such function: ' + name)
			}
			dollar[name] = known[name]
		},
		castRefToObject: reference => reference,
		deepUnwrap: value => JSON.parse(JSON.stringify(value)),
		unwrap: object => object.value === undefined ? object : object.value,
	}
	// Ref() holds one value; one made from a type name starts at zero, as typed storage does
	const ref = initial => [typeof initial === 'string' ? 0 : initial]
	const delay = () => {
		if (model.polls === null) {
			return
		}
		if (model.polls === 0) {
			throw STOP
		}
		model.polls--
	}
	return {$: dollar, ObjC: objc, Ref: ref, delay: delay}
}

// Runs the script made of `sources`, in order, with `argv` as its arguments, and gives the JSON
// its last line holds; null when it printed none.
function execute(model, sources, argv) {
	const globals = bridge(model)
	const body = sources.join('\n') + '\nreturn run'
	const run = new Function('$', 'ObjC', 'Ref', 'delay', body)(globals.$, globals.ObjC, globals.Ref, globals.delay)
	try {
		run(argv.map(String))
	} catch (stopped) {
		if (stopped !== STOP) {
			throw stopped
		}
	}
	const last = model.lines.length === 0 ? null : model.lines[model.lines.length - 1]
	return last === null ? null : JSON.parse(last)
}
