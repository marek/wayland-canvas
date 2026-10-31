import QtQuick
import WaylandCanvas.Ui
import "."
import "accounts.js" as Accounts

// One account in the list: its name, its system and address, the state its session's
// file gives, and Connect or Disconnect. A click on the row chooses it for editing.
Item {
	id: root

	required property var account
	property var api: null
	property bool selected: false
	readonly property alias session: session
	readonly property bool ended: session.phase === "ended"
	signal chosen()

	width: parent ? parent.width : 0
	height: info.implicitHeight + 2 * UiTheme.panelSpacing

	RemoteSession {
		id: session
		accountId: root.account.id
		watching: true
		api: root.api
	}

	Rectangle {
		anchors.fill: parent
		radius: UiTheme.radius
		visible: root.selected
		color: UiTheme.selected
	}

	Rectangle {
		anchors.fill: parent
		radius: UiTheme.radius
		visible: mouse.containsMouse
		color: UiTheme.hover
	}

	MouseArea {
		id: mouse
		anchors.fill: parent
		hoverEnabled: true
		cursorShape: Qt.PointingHandCursor
		onClicked: root.chosen()
	}

	Column {
		id: info
		anchors.left: parent.left
		anchors.leftMargin: UiTheme.rowInset
		anchors.right: trailing.left
		anchors.rightMargin: UiTheme.panelSpacing
		anchors.verticalCenter: parent.verticalCenter

		PanelText {
			width: parent.width
			elide: Text.ElideRight
			text: root.account.name
		}

		PanelText {
			width: parent.width
			elide: Text.ElideRight
			dim: true
			text: (Accounts.systemNames[root.account.system] || root.account.system)
				+ " \u00b7 " + root.account.address
		}

		PanelText {
			width: parent.width
			visible: root.ended && session.reason !== ""
			wrapMode: Text.WordWrap
			color: UiTheme.attention
			font.pixelSize: UiTheme.fontSmall
			text: session.reason
		}
	}

	Row {
		id: trailing
		anchors.right: parent.right
		anchors.rightMargin: UiTheme.rowInset
		anchors.verticalCenter: parent.verticalCenter
		spacing: UiTheme.panelSpacing

		PanelText {
			anchors.verticalCenter: parent.verticalCenter
			text: Accounts.phaseLabel(session.phase)
			dim: session.phase === "none"
			color: root.ended ? UiTheme.attention
				: session.phase === "connected" ? UiTheme.accent
				: session.phase === "none" ? UiTheme.muted : UiTheme.text
		}

		PanelButton {
			kind: "outline"
			text: session.running ? "Disconnect" : "Connect"
			onClicked: session.running ? session.disconnect() : session.connect()
		}
	}
}
