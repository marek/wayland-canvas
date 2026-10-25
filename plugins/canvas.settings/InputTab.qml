import QtQuick
import WaylandCanvas.Ui
import "."

// The Input tab: the keyboard's layouts and key repeat, the touchpad and the
// mouse, and the button swap, as canvas.conf's [input] section holds them
// (docs/intents/input/config-file.md). The list scrolls: the rows together
// are taller than an output.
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

	// canvas.conf's [input] values, as settings.get reports them, and the
	// bounds of each (null until they arrive).
	readonly property var input: model.settings && model.settings.input
		? model.settings.input : null
	readonly property var limits: model.settings && model.settings.fields
		? model.settings.fields : null

	// A setting's value, "" or 0 before the settings arrive.
	function value(param) {
		return input != null && input[param] !== undefined ? input[param] : ""
	}

	function number(param) {
		return input != null && input[param] !== undefined ? input[param] : 0
	}

	// Why a setting shows a fault: the write that just failed, else the
	// file's complaint about its line.
	function fault(param) {
		var written = model.fieldFault(param)
		if (written !== "") {
			return written
		}
		return limits != null && limits[param] !== undefined
			? model.fileError(limits[param].key) : ""
	}

	function bound(param, edge, fallback) {
		return limits != null && limits[param] !== undefined ? limits[param][edge] : fallback
	}

	// How the two ways of a pointer's acceleration read.
	readonly property var accelerations: [
		{name: "adaptive", label: "Adaptive", description: "Faster as the hand moves faster"},
		{name: "flat", label: "Flat", description: "One to one with the hand"}
	]

	Column {
		id: column
		width: root.width
		spacing: UiTheme.panelSpacing
		enabled: root.input != null

		PanelSectionHeader {
			text: "Keyboard"
		}

		TextSettingRow {
			label: "Layout"
			help: "Comma separated, like us,ru. Shortcuts are written on the first"
			value: root.value("keyboardLayout")
			fault: root.fault("keyboardLayout")
			onSaved: function(text) { root.model.setField("keyboardLayout", text) }
		}

		TextSettingRow {
			label: "Variant"
			help: "One per layout, like dvorak; empty is the default"
			value: root.value("keyboardVariant")
			fault: root.fault("keyboardVariant")
			onSaved: function(text) { root.model.setField("keyboardVariant", text) }
		}

		TextSettingRow {
			label: "Model"
			help: "Like pc105; empty is the default"
			value: root.value("keyboardModel")
			fault: root.fault("keyboardModel")
			onSaved: function(text) { root.model.setField("keyboardModel", text) }
		}

		TextSettingRow {
			label: "Options"
			help: "Like grp:alt_shift_toggle,caps:escape: layout switching and more"
			value: root.value("keyboardOptions")
			fault: root.fault("keyboardOptions")
			onSaved: function(text) { root.model.setField("keyboardOptions", text) }
		}

		TextSettingRow {
			label: "Repeat rate"
			help: "Keys per second while one is held; 0 stops the repeat"
			numeric: true
			value: String(root.number("repeatRate"))
			fault: root.fault("repeatRate")
			onSaved: function(text) { root.model.setField("repeatRate", parseInt(text)) }
		}

		TextSettingRow {
			label: "Repeat delay"
			help: "Milliseconds a key is held before it repeats"
			numeric: true
			value: String(root.number("repeatDelay"))
			fault: root.fault("repeatDelay")
			onSaved: function(text) { root.model.setField("repeatDelay", parseInt(text)) }
		}

		PanelSectionHeader {
			text: "Touchpad"
		}

		PanelSwitchRow {
			readonly property string failure: root.fault("tapToClick")

			label: "Tap to click"
			detail: failure !== "" ? failure
				: checked ? "One finger taps left, two right, three middle"
					: "A tap does nothing; press the pad to click"
			marked: failure !== ""
			clickable: false
			checked: root.input != null ? root.input.tapToClick === true : true
			onToggled: root.model.setField("tapToClick", !checked)
		}

		ChoiceRow {
			label: "Click by fingers"
			description: "A press is left with one finger, right with two, middle with three"
			chosen: root.value("touchpadClick") === "fingers"
			note: root.fault("touchpadClick")
			onPicked: root.model.setField("touchpadClick", "fingers")
		}

		ChoiceRow {
			label: "Click by area"
			description: "A press is left, middle or right by where on the pad it lands"
			chosen: root.value("touchpadClick") === "areas"
			note: root.fault("touchpadClick")
			onPicked: root.model.setField("touchpadClick", "areas")
		}

		PanelSwitchRow {
			readonly property string failure: root.fault("disableWhileTyping")

			label: "Pause while typing"
			detail: failure !== "" ? failure
				: checked ? "The touchpad ignores the hand while keys are typed"
					: "The touchpad works while keys are typed"
			marked: failure !== ""
			clickable: false
			checked: root.input != null ? root.input.disableWhileTyping === true : true
			onToggled: root.model.setField("disableWhileTyping", !checked)
		}

		SpeedRow {
			label: "Touchpad speed"
			help: "-100 the slowest, 100 the fastest, 0 the touchpad's own"
			from: root.bound("touchpadSpeed", "min", -100)
			to: root.bound("touchpadSpeed", "max", 100)
			value: root.number("touchpadSpeed")
			fault: root.fault("touchpadSpeed")
			onChose: function(speed) { root.model.setField("touchpadSpeed", speed) }
		}

		Repeater {
			model: root.accelerations

			ChoiceRow {
				required property var modelData

				label: "Touchpad acceleration: " + modelData.label.toLowerCase()
				description: modelData.description
				chosen: root.value("touchpadAcceleration") === modelData.name
				note: root.fault("touchpadAcceleration")
				onPicked: root.model.setField("touchpadAcceleration", modelData.name)
			}
		}

		PanelSectionHeader {
			text: "Mouse"
		}

		SpeedRow {
			label: "Mouse speed"
			help: "-100 the slowest, 100 the fastest, 0 the mouse's own"
			from: root.bound("mouseSpeed", "min", -100)
			to: root.bound("mouseSpeed", "max", 100)
			value: root.number("mouseSpeed")
			fault: root.fault("mouseSpeed")
			onChose: function(speed) { root.model.setField("mouseSpeed", speed) }
		}

		Repeater {
			model: root.accelerations

			ChoiceRow {
				required property var modelData

				label: "Mouse acceleration: " + modelData.label.toLowerCase()
				description: modelData.description
				chosen: root.value("mouseAcceleration") === modelData.name
				note: root.fault("mouseAcceleration")
				onPicked: root.model.setField("mouseAcceleration", modelData.name)
			}
		}

		PanelSectionHeader {
			text: "Buttons"
		}

		PanelSwitchRow {
			readonly property string failure: root.fault("leftHanded")

			label: "Left-handed"
			detail: failure !== "" ? failure
				: checked ? "The left and right buttons of the mouse and the touchpad are swapped"
					: "The left button is the main one"
			marked: failure !== ""
			clickable: false
			checked: root.input != null && root.input.leftHanded === true
			onToggled: root.model.setField("leftHanded", !checked)
		}
	}
}
