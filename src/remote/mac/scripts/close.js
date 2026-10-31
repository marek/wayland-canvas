// Arguments: pid, window id.
function closeWindow(pid, id) {
	const found = find(pid, id)
	if (found === null || !found.onscreen) {
		return `no window ${id} of pid ${pid} on screen`
	}
	const target = axWindow($.AXUIElementCreateApplication(pid), found)
	if (target === null) {
		return `the app has no accessibility window titled "${found.title}"`
	}
	const button = ax(target, 'AXCloseButton')
	if (button === null) {
		return 'the window has no close button'
	}
	const pressed = $.AXUIElementPerformAction(button, $('AXPress'))
	return pressed === 0 ? null : `the close button refused AXPress (${pressed})`
}

function run(argv) {
	answer(() => closeWindow(Number(argv[0]), Number(argv[1])))
}
