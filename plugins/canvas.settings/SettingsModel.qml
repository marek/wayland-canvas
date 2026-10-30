import QtQuick

// The settings window's model: canvas.conf as the compositor reports it
// (`settings.get`, kept current by the `settings` event), the chord
// recording that rides the same socket, the drafts of the commands and
// plugin actions lists, and the one write that changes the file, `set`. The tabs read this and write
// through it; none of them speaks to the socket itself.
Item {
	id: root

	property var api: null
	property bool open: false // the window is up; closing cancels a recording

	visible: false

	property var settings: null // the settings object (docs/intents/platform/ipc.md)
	property string settingsError: "" // settings.get itself failed

	function assignSettings(result) {
		var next = {}
		for (var key in result) {
			if (key !== "moved") {
				next[key] = result[key]
			}
		}
		settings = next
	}

	// What a reply's error says, "" when the call went through.
	function errorText(error) {
		return error === undefined || error === null ? "" : String(error)
	}

	// The panel's api arrives after the instance is created (the host
	// hands it over once its own wiring is done), so the first read rides
	// the opening, not the completion. Closing cancels a recording under
	// way: the compositor never holds the keyboard for a closed window.
	onOpenChanged: {
		if (open) {
			refresh()
		} else if (recording != null) {
			cancelRecording()
		}
	}

	function refresh() {
		api.compositor.call("settings.get", undefined, function(result, error) {
			settingsError = errorText(error)
			if (settingsError === "") {
				assignSettings(result)
			}
		})
	}

	Connections {
		target: root.api.compositor
		function onEvent(name, params) {
			if (name === "settings") {
				root.settingsError = ""
				root.settings = params
			}
		}
	}

	property var recording: null // {scope, action} while a capture runs

	function cancelRecording() {
		if (recording == null) {
			return
		}
		recording = null
		api.compositor.call("shortcut.cancel", undefined, function() {})
	}

	// Arms the capture for one row; a new call supersedes the one under
	// way (the compositor cancels it), and its late answer is dropped.
	function capture(scope, action, onKeys) {
		cancelRecording()
		recording = {scope: scope, action: action}
		api.compositor.call("shortcut.capture", {scope: scope}, function(result, error) {
			if (recording == null || recording.scope !== scope
					|| recording.action !== action) {
				return
			}
			recording = null
			var fault = errorText(error)
			if (fault !== "") {
				onKeys(null, fault)
				return
			}
			onKeys(result != null ? result.keys : null, "")
		})
	}

	// The fault line and the moved-chord line: one row each, the latest.
	property var faultRow: null // {scope, action} or {what} or {scope: "commands"} or {scope: "actions"}
	property string faultText: ""
	property var movedRow: null // {scope, action} of the last successful set
	property string movedText: ""

	function rowFault(entry) {
		return faultRow != null && faultRow.scope === entry.scope
			&& faultRow.action === entry.action ? faultText : ""
	}

	function rowNote(entry) {
		return movedRow != null && movedRow.scope === entry.scope
			&& movedRow.action === entry.action ? movedText : ""
	}

	// The fault line of a [gestures], [input] or [session] setting, by its param.
	function fieldFault(what) {
		return faultRow != null && faultRow.what === what ? faultText : ""
	}

	// The file's complaint about a setting's line, by its key in canvas.conf;
	// "" when the line has none. A write the file accepted can still be one
	// the compositor refuses (a keymap xkbcommon cannot compile).
	function fileError(key) {
		var errors = settings && settings.errors ? settings.errors : []
		for (var i = 0; i < errors.length; i++) {
			if (errors[i].text.indexOf(key + " ") === 0) {
				return errors[i].text
			}
		}
		return ""
	}

	// Where a moved chord came from: the loser action's label, the command
	// text when the loser was a [commands] entry, or the plugin action when
	// it was an [actions] entry.
	function movedFrom(moved) {
		var shortcuts = settings && settings.shortcuts ? settings.shortcuts : []
		for (var i = 0; i < shortcuts.length; i++) {
			if (shortcuts[i].scope === moved.scope
					&& shortcuts[i].action === moved.action) {
				return shortcuts[i].label
			}
		}
		if (moved.pluginAction) {
			return "the action " + moved.pluginAction
		}
		return "the command " + (moved.command || "")
	}

	function fail(faultKey, text) {
		faultRow = faultKey
		faultText = text
	}

	// One write to canvas.conf. A failure shows on the row `faultKey` names
	// ({scope, action}, {scope: "commands"}, {scope: "actions"} or {what}); an answer replaces
	// the settings and clears the fault line, and `then` sees it.
	function set(params, faultKey, then) {
		api.compositor.call("settings.set", params, function(result, error) {
			var fault = errorText(error)
			if (fault !== "") {
				fail(faultKey, fault)
				return
			}
			faultRow = null
			assignSettings(result)
			if (then !== undefined) {
				then(result)
			}
		})
	}

	// One setting of [gestures], [input] or [session], by its param in settings.get.
	function setField(what, value) {
		var params = {}
		params[what] = value
		set(params, {what: what})
	}

	// Save now: the compositor writes the session saved on purpose. The
	// settings event that follows carries the time of the save; a refusal
	// shows on the login choice's rows, where the button is.
	function saveSession() {
		api.compositor.call("session.save", undefined, function(result, error) {
			var fault = errorText(error)
			if (fault !== "") {
				fail({what: "restore"}, fault)
				return
			}
			faultRow = null
		})
	}

	function setKeys(scope, action, keys) {
		set({scope: scope, action: action, keys: keys}, {scope: scope, action: action},
			function(result) {
				movedRow = {scope: scope, action: action}
				movedText = ""
				var moved = result != null ? result.moved : null
				for (var i = 0; moved != null && i < moved.length; i++) {
					movedText += (movedText === "" ? "" : "  ")
						+ (moved[i].keys || []).join(", ") + " taken from "
						+ movedFrom(moved[i])
				}
			})
	}

	// A command being added: the file never holds half of it. The chord
	// and the command line wait here until both are given; one write
	// then adds the line.
	property var draft: null // {keys, command}, either still ""

	function commands() {
		var real = settings && settings.commands ? settings.commands : []
		return draft != null ? real.concat([draft]) : real
	}

	function commandCount() {
		return settings && settings.commands ? settings.commands.length : 0
	}

	function clearCommandsFault() {
		if (faultRow != null && faultRow.scope === "commands") {
			faultRow = null
		}
	}

	function saveCommands(commands) {
		set({commands: commands}, {scope: "commands"})
	}

	// The draft's command line is what the field holds when its recording
	// starts: set in place, the row stays up with the text in it until
	// the chord arrives.
	function holdDraftText(index, text) {
		if (draft != null && index === commandCount()) {
			draft.command = text
		}
	}

	function commandKeys(index, keys) {
		var commands = settings && settings.commands ? settings.commands.slice() : []
		if (draft != null && index === commands.length) {
			clearCommandsFault()
			draft = {keys: keys, command: draft.command}
			if (draft.command.trim() !== "") {
				commands.push({keys: keys, command: draft.command})
				saveCommands(commands)
			}
			return
		}
		if (index < commands.length) {
			commands[index] = {keys: keys, command: commands[index].command}
			saveCommands(commands)
		}
	}

	function commandText(index, text) {
		if (text.trim() === "") {
			return // an emptied field is not a command; the file keeps its line
		}
		var commands = settings && settings.commands ? settings.commands.slice() : []
		if (draft != null && index === commands.length) {
			draft = {keys: draft.keys, command: text}
			if (draft.keys == null || draft.keys === "") {
				fail({scope: "commands"}, "Record a chord first")
				return
			}
			commands.push({keys: draft.keys, command: text})
			saveCommands(commands)
			return
		}
		if (index < commands.length) {
			commands[index] = {keys: commands[index].keys, command: text}
			saveCommands(commands)
		}
	}

	// A recorded command lands in the file: the draft it filled is the
	// real row now. Watch the settings, not the draft, for when that is.
	onSettingsChanged: {
		if (draft != null && draft.keys != null && draft.keys !== "") {
			var real = settings && settings.commands ? settings.commands : []
			for (var i = 0; i < real.length; i++) {
				if (real[i].keys === draft.keys) {
					draft = null
					break
				}
			}
		}
		if (actionDraft != null && actionDraft.keys != null && actionDraft.keys !== "") {
			var bound = settings && settings.actions ? settings.actions : []
			for (var j = 0; j < bound.length; j++) {
				if (bound[j].keys === actionDraft.keys) {
					actionDraft = null
					break
				}
			}
		}
	}

	function removeCommand(index) {
		if (draft != null) {
			if (index === commandCount()) {
				draft = null
				return
			}
			draft = null // a remove also drops an unfilled draft
		}
		var commands = settings && settings.commands ? settings.commands.slice() : []
		if (index < commands.length) {
			commands.splice(index, 1)
			saveCommands(commands)
		}
	}

	// The plugin actions ([actions]) are the same kind of list as the
	// commands: a chord and the `<plugin id>/<action id>` it runs. A row
	// being added waits here until both are given.
	property var actionDraft: null // {keys, action}, either still ""

	function pluginActions() {
		var real = settings && settings.actions ? settings.actions : []
		return actionDraft != null ? real.concat([actionDraft]) : real
	}

	function pluginActionCount() {
		return settings && settings.actions ? settings.actions.length : 0
	}

	function clearPluginActionsFault() {
		if (faultRow != null && faultRow.scope === "actions") {
			faultRow = null
		}
	}

	function savePluginActions(actions) {
		set({actions: actions}, {scope: "actions"})
	}

	// What the row says about its action when no plugin declares it: the
	// shell logs the first run of such a line and does nothing else.
	function pluginActionWarning(entry) {
		if (entry == null || !entry.action || entry.action.trim() === "") {
			return ""
		}
		return api.actions.declared(entry.action) ? "" : "No plugin declares this action"
	}

	function holdActionDraftText(index, text) {
		if (actionDraft != null && index === pluginActionCount()) {
			actionDraft.action = text
		}
	}

	function pluginActionKeys(index, keys) {
		var actions = settings && settings.actions ? settings.actions.slice() : []
		if (actionDraft != null && index === actions.length) {
			clearPluginActionsFault()
			actionDraft = {keys: keys, action: actionDraft.action}
			if (actionDraft.action.trim() !== "") {
				actions.push({keys: keys, action: actionDraft.action})
				savePluginActions(actions)
			}
			return
		}
		if (index < actions.length) {
			actions[index] = {keys: keys, action: actions[index].action}
			savePluginActions(actions)
		}
	}

	function pluginActionName(index, text) {
		if (text.trim() === "") {
			return // an emptied field is not an action; the file keeps its line
		}
		var actions = settings && settings.actions ? settings.actions.slice() : []
		if (actionDraft != null && index === actions.length) {
			actionDraft = {keys: actionDraft.keys, action: text}
			if (actionDraft.keys == null || actionDraft.keys === "") {
				fail({scope: "actions"}, "Record a chord first")
				return
			}
			actions.push({keys: actionDraft.keys, action: text})
			savePluginActions(actions)
			return
		}
		if (index < actions.length) {
			actions[index] = {keys: actions[index].keys, action: text}
			savePluginActions(actions)
		}
	}

	function removePluginAction(index) {
		if (actionDraft != null) {
			if (index === pluginActionCount()) {
				actionDraft = null
				return
			}
			actionDraft = null // a remove also drops an unfilled draft
		}
		var actions = settings && settings.actions ? settings.actions.slice() : []
		if (index < actions.length) {
			actions.splice(index, 1)
			savePluginActions(actions)
		}
	}
}
