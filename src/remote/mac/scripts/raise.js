// Arguments: pid, window id.

// Unhides the app of `pid` when it is hidden: all its windows are off screen then.
function unhide(pid) {
	try {
		const running = $.NSRunningApplication.runningApplicationWithProcessIdentifier(pid)
		if (running.isHidden) {
			// a method without arguments runs when the property is read
			running.unhide
		}
	} catch (e) {
		// a process that is no application has no record
	}
}

function raise(pid, id) {
	const found = find(pid, id)
	if (found === null) {
		return `no window ${id} of pid ${pid} on screen`
	}
	const app = $.AXUIElementCreateApplication(pid)
	if (!found.onscreen) {
		unhide(pid)
	}
	const target = axWindow(app, found)
	if (!found.onscreen && target !== null) {
		// a minimized window stays in the Dock until AXMinimized is false; best effort, the raise goes on
		$.AXUIElementSetAttributeValue(target, $('AXMinimized'), $.NSNumber.numberWithBool(false))
	}
	const raised = target !== null && $.AXUIElementPerformAction(target, $('AXRaise')) === 0
	if (raised && $.AXUIElementSetAttributeValue(app, $('AXFrontmost'), $.NSNumber.numberWithBool(true)) === 0) {
		return null
	}
	// Some apps refuse AXRaise (System Settings does): bring the app itself forward.
	const activated = $.NSRunningApplication.runningApplicationWithProcessIdentifier(pid).activateWithOptions(3)
	return activated ? null : 'the app would not come forward'
}

function run(argv) {
	answer(() => raise(Number(argv[0]), Number(argv[1])))
}
