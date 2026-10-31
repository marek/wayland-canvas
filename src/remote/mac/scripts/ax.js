// An accessibility attribute of an element; null when the element has none.
function ax(element, attribute) {
	const ref = Ref()
	return $.AXUIElementCopyAttributeValue(element, $(attribute), ref) === 0 ? ObjC.castRefToObject(ref[0]) : null
}

// Whether an element's attribute is true; an element without the attribute says no.
function axFlag(element, attribute) {
	const value = ax(element, attribute)
	return value !== null && ObjC.unwrap(value) === true
}

// The ordinary window `id` of app `pid`: its title, its place among that app's windows of the
// same title, front to back, and whether it is on screen. Null when the app has no such window.
// A window that is not on screen is looked for among the app's off-screen ones.
function find(pid, id) {
	const shown = windows()
	const mine = shown.filter(w => w.kCGWindowOwnerPID === pid && w.kCGWindowLayer === 0)
	const wanted = mine.find(w => w.kCGWindowNumber === id)
	if (wanted) {
		const title = wanted.kCGWindowName || ''
		return {title: title, rank: mine.filter(w => (w.kCGWindowName || '') === title).indexOf(wanted), onscreen: true}
	}
	const away = offscreenWindows(shown).filter(w => w.kCGWindowOwnerPID === pid)
	const gone = away.find(w => w.kCGWindowNumber === id)
	if (!gone) {
		return null
	}
	const title = gone.kCGWindowName || ''
	return {title: title, rank: away.filter(w => (w.kCGWindowName || '') === title).indexOf(gone), onscreen: false}
}

// The accessibility window of `app` that `found` (from find) names. The window list gives no
// accessibility handle, so it is the one with the same title at the same place in the app's own
// order. Null when the app has none.
function axWindow(app, found) {
	const all = ax(app, 'AXWindows')
	let same = []
	for (let i = 0; all !== null && i < all.count; i++) {
		const window = all.objectAtIndex(i)
		const title = ax(window, 'AXTitle')
		if ((title === null ? '' : title.js) === found.title) {
			same.push(window)
		}
	}
	// off screen, the window is the app's minimized one when it has any
	if (!found.onscreen) {
		const minimized = same.filter(window => axFlag(window, 'AXMinimized'))
		if (minimized.length > 0) {
			same = minimized
		}
	}
	return same.length === 0 ? null : same[Math.min(found.rank, same.length - 1)]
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
