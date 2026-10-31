import Quickshell
import QtQuick
import WaylandCanvas.Ui
import "."

// One app bar: while its screen shows the overview, a strip of every open app
// slides in on the edge appbar.position names (docs/intents/shell/app-bar.md).
// A click goes to that app's window, which the compositor focuses and moves
// the view to (window.focus, docs/intents/platform/ipc.md). On the toolbar's
// own edge the two read as one strip: StripLayout places them by length.
EdgeStrip {
	id: root

	edge: api.shell.appBarPosition
	namespace: "wayland-canvas-app-bar"
	switchedOn: api.shell.appBarEnabled
	count: apps.length
	order: 1
	hoverIndex: indexOfKey(hoveredKey)
	label: {
		var app = appFor(hoveredKey)
		return app != null ? app.name : ""
	}
	catching: flyoutKey !== ""
	onDismissed: foldFlyout()

	// One entry per app in the order its first window opened, with a stable
	// key (the app id), its windows as the compositor lists them, the name of
	// the desktop entry the compositor names for them and the icon of the
	// first window.
	readonly property var apps: groupWindows()

	function groupWindows() {
		var windows = api.compositor != null
			? (api.compositor.state.windows || []) : []
		var byApp = ({})
		var out = []
		for (var i = 0; i < windows.length; i++) {
			var w = windows[i]
			var key = w.appId !== "" ? w.appId : ("window:" + w.id)
			if (byApp[key] === undefined) {
				byApp[key] = {
					key: key,
					appId: w.appId,
					name: entryName(w),
					icon: windowIcon(w),
					windows: [],
					minimized: true,
					focused: false,
				}
				out.push(byApp[key])
			}
			var app = byApp[key]
			app.windows.push(w)
			if (!w.minimized) {
				app.minimized = false
			}
			if (w.focused) {
				app.focused = true
			}
		}
		return out
	}

	// The desktop entry the window list names for a window: the compositor
	// applies the one rule that finds it from the app id, so the bar never
	// guesses (docs/intents/apps/desktop-entries.md).
	function desktopEntry(w) {
		if (!w.entry) {
			return null
		}
		return DesktopEntries.byId(w.entry)
	}

	function entryName(w) {
		var entry = desktopEntry(w)
		if (entry != null && entry.name !== "") {
			return entry.name
		}
		return w.appId !== "" ? w.appId : w.title
	}

	// The icon the window set for itself, which the compositor lists as a
	// theme name or a PNG it wrote (docs/intents/platform/ipc.md); the desktop
	// entry's when it set none or the theme does not hold its name.
	function windowIcon(w) {
		var own = w.icon
		if (own != null && own.file !== undefined) {
			return own.file
		}
		if (own != null && own.name !== undefined) {
			var named = Quickshell.iconPath(own.name, true)
			if (named !== "") {
				return named
			}
		}
		return entryIcon(w)
	}

	function entryIcon(w) {
		var entry = desktopEntry(w)
		if (entry == null || entry.icon === "") {
			return ""
		}
		return Quickshell.iconPath(entry.icon, true)
	}

	// The entry with `key`, as the list reads now.
	function appFor(key) {
		var index = indexOfKey(key)
		return index >= 0 ? apps[index] : null
	}

	function indexOfKey(key) {
		for (var i = 0; i < apps.length; i++) {
			if (apps[i].key === key) {
				return i
			}
		}
		return -1
	}

	// The entries' model: the apps' keys, brought to the list's order row by
	// row on every change, so an entry lives as long as its app and reads the
	// rest of it by key.
	ListModel {
		id: appKeys
		Component.onCompleted: root.syncApps()
	}

	onAppsChanged: syncApps()

	function syncApps() {
		syncKeys(appKeys, apps.map(function(app) { return app.key }))
	}

	// Brings the rows of `model` to `keys` in place: a key in both keeps its
	// row, moved when out of order; a key that left loses its row and one
	// that arrived gets one. A reset would destroy the items the pointer is
	// on.
	function syncKeys(model, keys) {
		for (var i = model.count - 1; i >= 0; i--) {
			if (keys.indexOf(model.get(i).key) < 0) {
				model.remove(i)
			}
		}
		for (var at = 0; at < keys.length; at++) {
			if (at < model.count && model.get(at).key === keys[at]) {
				continue
			}
			var from = -1
			for (var row = at + 1; row < model.count && from < 0; row++) {
				if (model.get(row).key === keys[at]) {
					from = row
				}
			}
			if (from < 0) {
				model.insert(at, {key: keys[at]})
			} else {
				model.move(from, at, 1)
			}
		}
	}

	Repeater {
		model: appKeys

		AppEntry {
			surface: root
		}
	}

	// An app's windows, listed beside its entry: one row per window, the
	// focused one marked. A click goes to that window.
	flyouts: Rectangle {
		id: flyout

		readonly property var app: root.appFor(root.flyoutKey)
		readonly property var box: root.squareBox(root.indexOfKey(root.flyoutKey))
		readonly property var spot: box != null
			? root.placeBeside(box, width, height, false, UiTheme.edgeMargin)
			: Qt.point(0, 0)

		visible: app != null && box != null
		width: 240
		height: rows.implicitHeight + 2 * UiTheme.panelPadding
		color: UiTheme.panel
		border.width: 1
		border.color: UiTheme.border
		radius: UiTheme.radius
		x: spot.x
		y: spot.y

		// The rows' model: the ids of the app's windows, kept like the
		// entries' keys, so a row lives as long as its window.
		ListModel {
			id: windowIds
		}

		onAppChanged: root.syncKeys(windowIds, app != null
			? app.windows.map(function(w) { return w.id }) : [])

		function windowFor(id) {
			var windows = app != null ? app.windows : []
			for (var i = 0; i < windows.length; i++) {
				if (windows[i].id === id) {
					return windows[i]
				}
			}
			return null
		}

		// Swallow the card's own padding: only a click truly outside folds.
		MouseArea {
			anchors.fill: parent
		}

		Column {
			id: rows
			anchors.fill: parent
			anchors.margins: UiTheme.panelPadding
			spacing: 2

			Repeater {
				model: windowIds

				PanelRow {
					required property int key
					readonly property var win: flyout.windowFor(key)

					label: win == null ? ""
						: (win.title !== "" ? win.title
							: (win.appId !== "" ? win.appId : "A window"))
					marked: win != null && win.focused === true
					detail: win != null && win.minimized === true ? "Minimized" : ""
					onClicked: root.goToWindow(key)
				}
			}
		}
	}

	// The entry the pointer is over, and the one whose window list is open,
	// both by key: the list is recomputed on every state change, so no app
	// object is held across one.
	property string hoveredKey: ""
	property string flyoutKey: ""

	// A click on an entry: one window goes straight there, several unfold
	// the list of them, and a second click on the entry folds it again.
	function appActivated(app) {
		if (app.windows.length === 0) {
			return
		}
		if (app.windows.length === 1) {
			goToWindow(app.windows[0].id)
			return
		}
		flyoutKey = flyoutKey === app.key ? "" : app.key
	}

	function foldFlyout() {
		flyoutKey = ""
	}

	// The compositor focuses the window and moves the view to it: its
	// desktop, else a view centred on it (docs/intents/platform/ipc.md).
	function goToWindow(id) {
		foldFlyout()
		api.compositor.call("window.focus", {window: id}, function(result, error) {
			// A window closed between the draw and the click: the list
			// catches up with the next event, and the view stays put.
			if (error !== null) {
				console.warn("[canvas.apps] window.focus: " + error)
			}
		})
	}

	onOverviewChanged: if (!overview) {
		hoveredKey = ""
		flyoutKey = ""
	}
}
