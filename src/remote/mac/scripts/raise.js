// Arguments: pid, window id.
function raise(pid, id) {
	const found = find(pid, id)
	if (found === null) {
		return `no window ${id} of pid ${pid} on screen`
	}
	const app = $.AXUIElementCreateApplication(pid)
	const target = axWindow(app, found)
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
