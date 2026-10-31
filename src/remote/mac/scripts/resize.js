// Arguments: pid, window id, width, height, in points.

// AXValueCreate takes a pointer to the struct, which the bridge's own description of it lacks.
ObjC.bindFunction('AXValueCreate', ['id', ['int', 'void *']])
// kAXValueCGSizeType
const CG_SIZE_TYPE = 2

function resize(pid, id, width, height) {
	if (!(width > 0 && height > 0)) {
		return `${width} x ${height} is no size`
	}
	const found = find(pid, id)
	if (found === null || !found.onscreen) {
		return `no window ${id} of pid ${pid} on screen`
	}
	const target = axWindow($.AXUIElementCreateApplication(pid), found)
	if (target === null) {
		return `the app has no accessibility window titled "${found.title}"`
	}
	const size = $.AXValueCreate(CG_SIZE_TYPE, Ref($.CGSizeMake(width, height)))
	const set = $.AXUIElementSetAttributeValue(target, $('AXSize'), size)
	return set === 0 ? null : `AXSize was refused (${set})`
}

function run(argv) {
	answer(() => resize(Number(argv[0]), Number(argv[1]), Number(argv[2]), Number(argv[3])))
}
