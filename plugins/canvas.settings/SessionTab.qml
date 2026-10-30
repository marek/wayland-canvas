import QtQuick
import WaylandCanvas.Ui

// The Session tab: what a login brings back, the idle timeouts before the
// screen locks and before the screens turn off, and the night light
// (docs/intents/shell/settings.md). The list scrolls: the rows together are
// taller than an output.
Flickable {
	id: root

	required property var model // the SettingsModel
	required property real maxHeight // the most the list may take

	width: parent.width
	implicitHeight: Math.min(contentHeight, maxHeight)
	height: implicitHeight
	contentWidth: width
	contentHeight: column.implicitHeight
	clip: true

	// canvas.conf's [session] values, as settings.get reports them.
	readonly property var session: model.settings && model.settings.session
		? model.settings.session : null
	readonly property int lockIdleMinutes: session != null ? session.lockIdleMinutes : 5
	readonly property int screenOffIdleMinutes: session != null
		? session.screenOffIdleMinutes : 10
	readonly property string restore: session != null && session.restore !== undefined
		? session.restore : "logout"
	// When Save now last wrote the saved session, an ISO 8601 string; null
	// when none was saved.
	readonly property var savedAt: session != null && session.savedAt
		? session.savedAt : null

	// The idle timeouts the page offers, in minutes; 0 is never.
	readonly property var idleChoices: [1, 5, 10, 30, 0]

	// What a login brings back, as `[session] restore` names it
	// (docs/intents/workspace/restore-at-login.md). The saved choice's second
	// line is the time of the last save.
	readonly property var restoreChoices: [
		{name: "logout", label: "Reopen what was open when I logged out",
			description: "The desktops, each screen's view and the apps"},
		{name: "saved", label: "Open my saved session", description: ""},
		{name: "off", label: "Reopen nothing",
			description: "The canvas starts fresh, as at a first start"}
	]

	function idleLabel(minutes) {
		if (minutes === 0) {
			return "Never"
		}
		return minutes === 1 ? "After a minute" : "After " + minutes + " minutes"
	}

	// The time of the last save: the clock alone for today's, the day first
	// for an earlier one.
	function savedText() {
		if (savedAt === null) {
			return "Nothing saved yet"
		}
		var when = new Date(savedAt)
		var clock = Qt.formatTime(when, "HH:mm")
		return when.toDateString() === new Date().toDateString()
			? "Saved at " + clock : "Saved " + Qt.formatDate(when, "d MMM") + " at " + clock
	}

	Column {
		id: column
		width: root.width
		spacing: UiTheme.panelSpacing

		PanelSectionHeader {
			text: "When I log in"
		}

		Repeater {
			model: root.restoreChoices

			delegate: ChoiceRow {
				required property var modelData

				label: modelData.label
				description: modelData.name === "saved"
					? root.savedText() : modelData.description
				chosen: root.restore === modelData.name
				note: root.model.fieldFault("restore")
				onPicked: root.model.setField("restore", modelData.name)

				PanelButton {
					visible: modelData.name === "saved"
					kind: "outline"
					text: "Save now"
					onClicked: root.model.saveSession()
				}
			}
		}

		PanelSectionHeader {
			text: "Lock the screen"
		}

		Repeater {
			model: root.idleChoices

			delegate: ChoiceRow {
				required property int modelData

				label: root.idleLabel(modelData)
				description: modelData === 0
					? "The screen never locks on its own" : "Of no input"
				chosen: root.lockIdleMinutes === modelData
				note: root.model.fieldFault("lockIdleMinutes")
				onPicked: root.model.setField("lockIdleMinutes", modelData)
			}
		}

		PanelSectionHeader {
			text: "Turn the screens off"
		}

		Repeater {
			model: root.idleChoices

			delegate: ChoiceRow {
				required property int modelData

				label: root.idleLabel(modelData)
				description: modelData === 0
					? "The screens never turn off on their own" : "Of no input"
				chosen: root.screenOffIdleMinutes === modelData
				note: root.model.fieldFault("screenOffIdleMinutes")
				onPicked: root.model.setField("screenOffIdleMinutes", modelData)
			}
		}

		PanelSectionHeader {
			text: "Night light"
		}

		NightLightControl {
			label: "Warm the screen"
			settings: root.model.settings
			onChose: function(param, value) { root.model.setField(param, value) }
		}
	}
}
