import QtQuick
import WaylandCanvas.Ui

// One app of the app bar: the icon its first window set for itself, else its
// desktop entry's (the app id's first letter when neither gives one) with a
// dot per window up to two, dimmed while all its windows are minimized and
// accented while it holds the focus. A click goes to its window, or unfolds
// the list of them when it has several (docs/intents/shell/app-bar.md). The
// entry lives as long as its app and reads the app by key, so a title that
// changes changes what it shows and nothing else.
Item {
	id: root

	required property string key // the app's key, its row in the bar's model
	property var surface: null // the app bar surface, which acts on clicks

	// The grouped entry as the bar's list reads now: key, appId, name, icon,
	// windows. Null in the moment between the app's last window closing and
	// the entry going.
	readonly property var app: surface != null ? surface.appFor(key) : null

	// The strip lays the entry out; the square is its.
	width: surface != null ? surface.squareSize : 0
	height: width

	readonly property string mark: app != null && app.name !== ""
		? app.name.substring(0, 1).toUpperCase() : "?"
	readonly property bool dim: app != null && app.minimized
	readonly property bool open: surface != null && app != null
		&& surface.flyoutKey === app.key
	// config::app_bar_icon: the logical size the compositor advertises, at one
	// and two times the scale, for a window's own icon.
	readonly property int iconSize: 24

	Rectangle {
		anchors.fill: parent
		radius: UiTheme.radius
		visible: mouse.containsMouse || root.open
		color: root.open ? UiTheme.selected : UiTheme.hover
	}

	// The icon the app's list entry carries; the letter stands in for an app
	// without one (or whose icon the theme does not hold).
	Image {
		anchors.centerIn: parent
		width: root.iconSize
		height: root.iconSize
		sourceSize.width: root.iconSize
		sourceSize.height: root.iconSize
		fillMode: Image.PreserveAspectFit
		smooth: true
		opacity: root.dim ? 0.55 : 1
		visible: status === Image.Ready
		source: root.app != null && root.app.icon !== "" ? root.app.icon : ""
	}

	Text {
		anchors.centerIn: parent
		visible: root.app == null || root.app.icon === ""
		text: root.mark
		color: root.app != null && root.app.focused
			? UiTheme.accent : (root.dim ? UiTheme.muted : UiTheme.text)
		font {
			family: UiTheme.fontFamily
			pixelSize: UiTheme.fontIcon
			bold: root.app != null && root.app.focused
		}
		renderType: Text.NativeRendering
	}

	// One dot, or two for an app with more than one window; the accent
	// marks the app holding the focus.
	Row {
		anchors.horizontalCenter: parent.horizontalCenter
		anchors.bottom: parent.bottom
		anchors.bottomMargin: 4
		spacing: 3

		Repeater {
			model: root.app != null && root.app.windows.length > 1 ? 2 : 1

			Rectangle {
				width: 3
				height: 3
				radius: 1.5
				color: root.app != null && root.app.focused ? UiTheme.accent
					: (root.dim ? UiTheme.muted : UiTheme.text)
			}
		}
	}

	MouseArea {
		id: mouse
		anchors.fill: parent
		hoverEnabled: true
		onEntered: if (root.surface != null) {
			root.surface.hoveredKey = root.key
		}
		onExited: if (root.surface != null && root.surface.hoveredKey === root.key) {
			root.surface.hoveredKey = ""
		}
		onClicked: if (root.surface != null && root.app != null) {
			root.surface.appActivated(root.app)
		}
	}
}
