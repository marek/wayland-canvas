import Quickshell.Services.UPower
import QtQuick
import WaylandCanvas.Ui
import "."
import "logoutChoice.js" as LogoutChoice

// The power panel: the battery (level, state, time left), the power profile
// where the system offers one, and the session actions — the power menu
// lives here.
PanelCard {
	id: root

	// Wide enough for the Log out question's switch label on one line.
	panelWidth: 310

	readonly property var battery: PowerState.battery
	readonly property bool present: PowerState.present

	// Power profiles the system offers; balanced always, power saver with
	// it, performance only where the platform has one.
	readonly property var profiles: PowerProfiles.hasPerformanceProfile
		? [PowerProfile.PowerSaver, PowerProfile.Balanced, PowerProfile.Performance]
		: [PowerProfile.PowerSaver, PowerProfile.Balanced]

	// The next login's switch, under the Log out question
	// (docs/intents/workspace/restore-at-login.md; logoutChoice.js).
	property var settings: null // the settings.get answer, kept by the settings event
	property var chosen: null // the switch as the user last turned it; null until then
	readonly property bool settingsKnown: LogoutChoice.known(settings)
	readonly property bool reopen: LogoutChoice.reopen(settings, chosen)

	function readSettings() {
		api.compositor.call("settings.get", undefined, function(result, error) {
			if (result != null) {
				settings = result
			}
		})
	}

	onOpenChanged: if (open) {
		readSettings()
	}

	Connections {
		target: root.api.compositor
		function onEvent(name, params) {
			if (name === "settings") {
				root.settings = params
			}
		}
	}

	Connections {
		target: logoutRow
		function onAskingChanged() {
			if (logoutRow.asking) {
				root.chosen = null
			}
		}
	}

	// Seconds left, by direction: emptying on battery, filling while
	// charging. Firmware can report nonsense ranges (weeks): show nothing
	// rather than a lie.
	function timeLeft() {
		if (battery == null) {
			return ""
		}
		var charging = battery.state === UPowerDeviceState.Charging
			|| battery.state === UPowerDeviceState.PendingCharge
		var seconds = charging ? battery.timeToFull : battery.timeToEmpty
		if (seconds <= 0 || seconds > 72 * 3600) {
			return ""
		}
		var hours = Math.floor(seconds / 3600)
		var minutes = Math.floor((seconds % 3600) / 60)
		var clock = hours + ":" + (minutes < 10 ? "0" : "") + minutes
		return charging ? clock + " to full" : clock + " left"
	}

	function stateName() {
		if (battery == null) {
			return ""
		}
		switch (battery.state) {
		case UPowerDeviceState.Charging:
			return "Charging"
		case UPowerDeviceState.Discharging:
			return "On battery"
		case UPowerDeviceState.FullyCharged:
			return "Fully charged"
		case UPowerDeviceState.PendingCharge:
			return "Waiting to charge"
		case UPowerDeviceState.Empty:
			return "Empty"
		default:
			return "Unknown"
		}
	}

	function profileName(profile) {
		switch (profile) {
		case PowerProfile.PowerSaver:
			return "Power saver"
		case PowerProfile.Performance:
			return "Performance"
		default:
			return "Balanced"
		}
	}

	// The battery: everything the bar glyph says, spelled out.
	PanelHero {
		glyph: root.present ? PowerState.glyph() : "󰁹"
		title: root.present ? PowerState.level + "%" : "No battery"
		meta: root.stateName() + (root.timeLeft() !== "" ? " · " + root.timeLeft() : "")
	}

	PanelSectionHeader {
		text: "Power profile"
	}

	Repeater {
		model: root.profiles

		PanelRow {
			id: row
			required property var modelData
			readonly property var profile: modelData
			readonly property bool current: PowerProfiles.profile === profile
			glyph: current ? "󰄬" : ""
			label: root.profileName(profile)
			onClicked: PowerProfiles.profile = profile
		}
	}

	PanelSectionHeader {
		text: "Session"
	}

	// Suspend runs at once; the rest ask first. Log out takes the
	// compositor's asking way out (it closes the windows, then ends the
	// session) rather than ending it at once.
	PowerAction {
		api: root.api
		shown: root.open
		title: "Suspend"
		confirm: false
		command: ["systemctl", "suspend"]
	}

	PowerAction {
		api: root.api
		shown: root.open
		title: "Restart"
		question: "Restart?"
		verb: "Restart"
		command: ["systemctl", "reboot"]
	}

	PowerAction {
		api: root.api
		shown: root.open
		title: "Power off"
		question: "Power off?"
		verb: "Power off"
		command: ["systemctl", "poweroff"]
	}

	PowerAction {
		id: logoutRow
		api: root.api
		shown: root.open
		title: "Log out"
		question: "Log out?"
		verb: "Log out"
		method: "logout"
		params: LogoutChoice.params(root.settings, root.chosen)
	}

	PanelSwitchRow {
		visible: logoutRow.asking && root.settingsKnown
		label: "Reopen these windows next time"
		checked: root.reopen
		onToggled: root.chosen = !root.reopen
	}
}
