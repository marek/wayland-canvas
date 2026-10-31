// kAXValueCGPointType and kAXValueCGSizeType
const AX_VALUE_POINT = 1
const AX_VALUE_SIZE = 2
// Accessibility and the window list may differ by a rounding in a window's frame, in points.
const FRAME_TOLERANCE_POINTS = 1

// Binds a C function the bridge's headers lack, or describe without their pointer arguments. A Mac
// without it fails where the function is called, and each caller handles that.
function bind(name, signature) {
	try {
		ObjC.bindFunction(name, signature)
	} catch (e) {
		// no such function here
	}
}

// The window list's number of an accessibility window comes from a call the framework keeps to
// itself.
bind('_AXUIElementGetWindow', ['int', ['id', 'void *']])
bind('AXValueGetValue', ['bool', ['id', 'int', 'void *']])

// An accessibility attribute of an element; null when the element has none.
function ax(element, attribute) {
	const ref = Ref()
	return $.AXUIElementCopyAttributeValue(element, $(attribute), ref) === 0 ? ObjC.castRefToObject(ref[0]) : null
}

// The window `id` of app `pid`: its bounds in the window list's points and whether it is on
// screen. A window that is not on screen is looked for among the app's off-screen ones. Null when
// the app has no such window.
function find(pid, id) {
	const shown = windows()
	const is = w => w.kCGWindowOwnerPID === pid && w.kCGWindowLayer === 0 && w.kCGWindowNumber === id
	const onscreen = shown.find(is)
	const away = onscreen ? undefined : offscreenWindows(shown).find(is)
	const listed = onscreen || away
	return listed ? {id: id, bounds: listed.kCGWindowBounds, onscreen: onscreen !== undefined} : null
}

// The window list's number of an accessibility window; null when this Mac cannot say.
function windowNumber(window) {
	try {
		const number = Ref('uint32_t')
		return $._AXUIElementGetWindow(window, number) === 0 ? Number(number[0]) : null
	} catch (e) {
		return null
	}
}

// The struct an element's attribute holds, read as `type`, with `empty` giving its shape; null when
// it cannot be read.
function axStruct(element, attribute, type, empty) {
	try {
		const value = ax(element, attribute)
		const out = Ref(empty)
		return value !== null && $.AXValueGetValue(value, type, out) ? out[0] : null
	} catch (e) {
		return null
	}
}

function near(a, b) {
	return Math.abs(a - b) <= FRAME_TOLERANCE_POINTS
}

// Whether the accessibility window is at the place and of the size `bounds` gives.
function hasFrame(window, bounds) {
	const at = axStruct(window, 'AXPosition', AX_VALUE_POINT, $.CGPointMake(0, 0))
	const size = axStruct(window, 'AXSize', AX_VALUE_SIZE, $.CGSizeMake(0, 0))
	return at !== null && size !== null && near(at.x, bounds.X) && near(at.y, bounds.Y)
		&& near(size.width, bounds.Width) && near(size.height, bounds.Height)
}

// The accessibility window of `app` that is the window `found` (from find): the one the private
// call numbers as the window list does, else the one at the place and of the size the list gives
// among those the call cannot number. Null when there is none, and when two have that frame:
// either would be a guess.
function axWindow(app, found) {
	const all = ax(app, 'AXWindows')
	const list = []
	for (let i = 0; all !== null && i < all.count; i++) {
		list.push(all.objectAtIndex(i))
	}
	const numbers = list.map(windowNumber)
	const numbered = list.filter((window, i) => numbers[i] === found.id)
	if (numbered.length === 1) {
		return numbered[0]
	}
	const unnumbered = list.filter((window, i) => numbers[i] === null && hasFrame(window, found.bounds))
	return unnumbered.length === 1 ? unnumbered[0] : null
}

// Prints the answer line for `action`, which returns null when it worked and the reason when
// it did not.
function answer(action) {
	let reason
	try {
		reason = $.AXIsProcessTrusted() ? action() : 'Accessibility is not granted to the SSH side'
	} catch (e) {
		reason = String(e)
	}
	emit(JSON.stringify(reason === null ? {ok: true} : {ok: false, reason: reason}))
}
