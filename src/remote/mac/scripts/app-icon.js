// Arguments: `bundle <identifier>` or `pid <number>`, then each size wanted in pixels.

// The icon of the app, as an NSImage; throws why there is none.
function iconOf(kind, value) {
	const workspace = $.NSWorkspace.sharedWorkspace
	if (kind === 'bundle') {
		const url = workspace.URLForApplicationWithBundleIdentifier($(value))
		if (url.isNil()) {
			throw `no app has the bundle identifier ${value}`
		}
		return workspace.iconForFile(url.path)
	}
	if (kind !== 'pid') {
		throw `${kind} is neither bundle nor pid`
	}
	const pid = Number(value)
	const app = Number.isInteger(pid) && pid > 0 ? $.NSRunningApplication.runningApplicationWithProcessIdentifier(pid) : null
	if (app === null || app.isNil()) {
		throw `no app runs as pid ${value}`
	}
	const icon = app.icon
	if (icon.isNil()) {
		throw `the app of pid ${value} has no icon`
	}
	return icon
}

// The icon drawn at size x size pixels into a bitmap of its own, which no file ever holds: its
// bytes in base64, four to a pixel, rows packed, red green blue and alpha, premultiplied.
function pixels(image, size) {
	const rep = $.NSBitmapImageRep.alloc.initWithBitmapDataPlanesPixelsWidePixelsHighBitsPerSampleSamplesPerPixelHasAlphaIsPlanarColorSpaceNameBytesPerRowBitsPerPixel(
		null, size, size, 8, 4, true, false, $.NSDeviceRGBColorSpace, size * 4, 32)
	if (rep.isNil()) {
		throw `no bitmap of ${size} x ${size} pixels`
	}
	const context = $.NSGraphicsContext.graphicsContextWithBitmapImageRep(rep)
	$.NSGraphicsContext.setCurrentContext(context)
	context.imageInterpolation = $.NSImageInterpolationHigh
	image.drawInRectFromRectOperationFraction($.NSMakeRect(0, 0, size, size), $.NSZeroRect, $.NSCompositingOperationCopy, 1)
	// the bitmap's bytes through its CGImage, which hands them over as data, not a pointer
	const picture = rep.CGImage
	// the bridge hands 64-bit integers back as text, so each is read through Number
	const layout = Number($.CGImageGetBitsPerPixel(picture)) === 32 && Number($.CGImageGetBitsPerComponent(picture)) === 8
		&& Number($.CGImageGetBytesPerRow(picture)) === size * 4
		&& Number($.CGImageGetBitmapInfo(picture)) === Number($.kCGImageAlphaPremultipliedLast)
	if (!layout) {
		throw 'the bitmap is not premultiplied RGBA'
	}
	const data = ObjC.castRefToObject($.CGDataProviderCopyData($.CGImageGetDataProvider(picture)))
	if (Number(data.length) !== size * size * 4) {
		throw `the bitmap holds ${data.length} bytes, not ${size * size * 4}`
	}
	return ObjC.unwrap(data.base64EncodedStringWithOptions(0))
}

function icons(argv) {
	const sizes = argv.slice(2).map(Number)
	if (argv.length < 3 || sizes.some(s => !Number.isInteger(s) || s < 1 || s > 1024)) {
		throw 'the sizes wanted are whole numbers of pixels from 1 to 1024'
	}
	const image = iconOf(argv[0], argv[1])
	return sizes.map(size => ({size: size, rgba: pixels(image, size)}))
}

function run(argv) {
	let answer
	try {
		answer = {ok: true, icons: icons(argv)}
	} catch (e) {
		answer = {ok: false, reason: String(e)}
	}
	emit(JSON.stringify(answer))
}
