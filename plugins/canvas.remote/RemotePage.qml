import QtQuick
import WaylandCanvas.Ui
import "."
import "accounts.js" as Accounts

// The Remote desktops panel's page (docs/intents/apps/remote-desktops.md): the accounts
// as a list with their sessions' state, and a form to add, edit, remove and test one.
// The accounts are accounts.json in the plugin's storage, the passwords the keyring's,
// and a session is a `wayland-canvas-remote` process this page only starts and stops.
// The page is as tall as its content, up to the height the card leaves; beyond that it
// scrolls.
Flickable {
	id: root

	required property var api // the plugin's own
	required property real maxHeight // the most the page may take

	readonly property real gap: UiTheme.panelSpacing
	// Windows one by one is experimental: off until canvas.remote's own switch turns it on
	// (docs/intents/apps/remote-desktops.md, Accounts).
	readonly property bool allowOneByOne: api.plugin.settings.windowsOneByOne === true

	property string notice: ""
	property bool noticeFault: false
	// A keyring call is out: Save and Remove wait for it.
	property bool busy: false

	implicitHeight: Math.min(page.implicitHeight, maxHeight)
	height: implicitHeight
	contentWidth: width
	contentHeight: page.implicitHeight
	clip: true
	boundsBehavior: Flickable.StopAtBounds

	AccountsFile {
		id: store
		api: root.api
	}

	Keyring {
		id: keyring
	}

	CheckRun {
		id: check

		onPartsChanged: root.showResults()
		onOutcomeChanged: root.showResults()
	}

	// The form's account as the fields hold it; the password lives here and nowhere
	// else, and only until the keyring has it.
	QtObject {
		id: draft

		property bool open: false
		property bool isNew: false
		property string accountId: ""
		property string name: ""
		property string system: "macos"
		property string address: ""
		property string user: ""
		property string password: ""
		property string windows: "one-by-one"
		property string connection: "ssh"
		property string keys: "alt-command"
		property bool clipboard: true
		property bool sudo: false

		function load(account) {
			accountId = account.id
			name = account.name
			system = account.system
			address = account.address
			user = account.user
			password = ""
			windows = account.windows
			connection = account.connection
			keys = account.keys
			clipboard = account.clipboard
			sudo = account.sudo
		}

		function fields() {
			return {
				id: accountId, name: name, system: system, address: address, user: user,
				password: password, windows: windows, connection: connection, keys: keys,
				clipboard: clipboard, sudo: sudo,
			}
		}
	}

	function say(text, fault) {
		notice = text
		noticeFault = fault
	}

	// The check's rows land below the form: keep the newest in view.
	function showResults() {
		Qt.callLater(function() {
			root.contentY = Math.max(0, root.contentHeight - root.height)
		})
	}

	function openNew() {
		check.stop()
		draft.load(Accounts.blank())
		draft.isNew = true
		draft.open = true
		say("", false)
	}

	function openEdit(account) {
		check.stop()
		draft.load(account)
		draft.isNew = false
		draft.open = true
		say("", false)
	}

	function close() {
		check.stop()
		draft.open = false
		say("", false)
	}

	function sessionOf(id) {
		for (var i = 0; i < rows.count; i++) {
			var row = rows.itemAt(i)
			if (row !== null && row.account.id === id) {
				return row.session
			}
		}
		return null
	}

	// Writes the password to the keyring, when one was typed, and then the account to the
	// file: a keyring that refuses leaves both as they were. `then` runs once both are done.
	function save(then) {
		if (busy) {
			return
		}
		var fields = draft.fields()
		var problem = Accounts.problemWith(fields, draft.isNew)
		if (problem !== "") {
			say(problem, true)
			return
		}
		if (store.fault !== "") {
			say("accounts.json is not usable, so nothing was saved: " + store.fault + ".", true)
			return
		}
		var account = Object.assign({}, fields, {
			id: draft.isNew ? store.newId(fields.name) : draft.accountId,
			name: fields.name.trim(),
			address: fields.address.trim(),
			user: fields.user.trim(),
		})
		var keep = function() {
			store.save(account)
			draft.load(store.find(account.id) || account)
			draft.isNew = false
			say(fields.password !== "" ? "Saved. The password is in the keyring." : "Saved.", false)
			if (then) {
				then()
			}
		}
		if (fields.password === "") {
			keep()
			return
		}
		busy = true
		keyring.store(account.id, "wayland-canvas remote: " + account.name, fields.password,
			function(fault) {
				busy = false
				if (fault !== "") {
					say(fault, true)
					return
				}
				keep()
			})
	}

	// Test checks the saved account: edits not yet saved are saved first.
	function test() {
		var saved = draft.isNew ? null : store.find(draft.accountId)
		if (saved !== null && Accounts.unchanged(draft.fields(), saved)) {
			check.start(saved.id)
			return
		}
		save(function() { check.start(draft.accountId) })
	}

	// Disconnects the account, clears its password from the keyring and takes it from
	// the file. A keyring that cannot be cleared is said, and the account goes anyway: a
	// page that could not remove an account without one would hold a hand-edited entry for good.
	function remove() {
		if (busy || draft.isNew) {
			return
		}
		var account = store.find(draft.accountId)
		if (account === null) {
			close()
			return
		}
		var session = sessionOf(account.id)
		if (session !== null) {
			session.disconnect()
		}
		busy = true
		keyring.clear(account.id, function(fault) {
			busy = false
			store.remove(account.id)
			close()
			say(fault === "" ? "Removed " + account.name + "."
				: "Removed " + account.name + ". " + fault, fault !== "")
		})
	}

	Column {
		id: page

		width: root.width
		spacing: root.gap

		Item {
			width: parent.width
			height: UiTheme.rowHeight

			PanelSectionHeader {
				x: UiTheme.rowInset
				width: parent.width - addButton.width - 2 * UiTheme.rowInset
				height: parent.height
				text: "Remote desktops"
			}

			PanelButton {
				id: addButton
				anchors.right: parent.right
				anchors.rightMargin: UiTheme.rowInset
				anchors.verticalCenter: parent.verticalCenter
				kind: "outline"
				text: "Add"
				onClicked: root.openNew()
			}
		}

		Column {
			id: notices

			width: parent.width
			visible: root.notice !== "" || store.fault !== "" || store.problems.length > 0

			PanelText {
				x: UiTheme.rowInset
				width: parent.width - 2 * UiTheme.rowInset
				visible: root.notice !== ""
				wrapMode: Text.WordWrap
				color: root.noticeFault ? UiTheme.attention : UiTheme.accent
				text: root.notice
			}

			PanelText {
				x: UiTheme.rowInset
				width: parent.width - 2 * UiTheme.rowInset
				visible: store.fault !== ""
				wrapMode: Text.WordWrap
				color: UiTheme.attention
				text: "accounts.json is not usable (" + store.fault + "); the page saves nothing over it."
			}

			Repeater {
				model: store.problems

				PanelText {
					required property var modelData

					x: UiTheme.rowInset
					width: notices.width - 2 * UiTheme.rowInset
					wrapMode: Text.WordWrap
					color: UiTheme.attention
					text: modelData.reason
				}
			}
		}

		PanelText {
			x: UiTheme.rowInset
			width: parent.width - 2 * UiTheme.rowInset
			height: UiTheme.rowHeight
			visible: store.accounts.length === 0 && store.fault === ""
			verticalAlignment: Text.AlignVCenter
			dim: true
			text: "No remote desktops yet. Add one to bring a Mac's windows onto the canvas."
		}

		Column {
			width: parent.width

			Repeater {
				id: rows

				model: store.accounts

				AccountRow {
					required property var modelData

					account: modelData
					api: root.api
					selected: draft.open && !draft.isNew && draft.accountId === modelData.id
					onChosen: root.openEdit(modelData)
				}
			}
		}

		Column {
			id: form

			width: parent.width
			visible: draft.open
			spacing: root.gap

			PanelSeparator {}

			Row {
				width: parent.width

				FormField {
					width: parent.width / 2
					label: "Name"
					text: draft.name
					onEdited: function(text) { draft.name = text }
					onAccepted: root.save()
				}

				FormChoice {
					width: parent.width / 2
					label: "System"
					choices: Accounts.systemChoices(draft.system)
					current: draft.system
					onChosen: function(id) { draft.system = id }
				}
			}

			Row {
				width: parent.width

				FormField {
					width: parent.width / 2
					label: "Address"
					placeholder: "host or IP[:port]"
					text: draft.address
					onEdited: function(text) { draft.address = text }
					onAccepted: root.save()
				}

				FormField {
					width: parent.width / 2
					label: "User"
					text: draft.user
					onEdited: function(text) { draft.user = text }
					onAccepted: root.save()
				}
			}

			Row {
				width: parent.width

				FormField {
					width: parent.width / 2
					label: "Password"
					password: true
					placeholder: draft.isNew ? "required" : "empty keeps it"
					text: draft.password
					onEdited: function(text) { draft.password = text }
					onAccepted: root.save()
				}

				FormSwitch {
					width: parent.width / 2
					label: "Clipboard"
					checked: draft.clipboard
					onToggled: draft.clipboard = !draft.clipboard
				}
			}

			Row {
				width: parent.width

				FormChoice {
					width: parent.width / 2
					label: "Windows"
					choices: Accounts.windowChoices
					current: draft.windows
					onChosen: function(id) { draft.windows = id }
				}

				FormChoice {
					width: parent.width / 2
					label: "Connection"
					choices: Accounts.connectionChoices
					current: draft.connection
					onChosen: function(id) { draft.connection = id }
				}
			}

			PanelText {
				x: UiTheme.rowInset
				width: parent.width - 2 * UiTheme.rowInset
				visible: draft.windows === "one-by-one" && !allowOneByOne
				wrapMode: Text.WordWrap
				color: UiTheme.attention
				font.pixelSize: UiTheme.fontSmall
				text: "Windows one by one is experimental and off: turn it on for Remote in "
					+ "Settings > Plugins. Until then this account connects with the Mac's "
					+ "screen as one window."
			}

			FormChoice {
				width: parent.width
				label: "Keys"
				choices: Accounts.keyChoices
				current: draft.keys
				onChosen: function(id) { draft.keys = id }
			}

			PanelText {
				x: UiTheme.rowInset
				width: parent.width - 2 * UiTheme.rowInset
				visible: draft.connection === "direct"
				wrapMode: Text.WordWrap
				color: UiTheme.attention
				font.pixelSize: UiTheme.fontSmall
				text: "Direct reaches Screen Sharing without Remote Login: after the login, keys "
					+ "and picture travel in the clear. Use it only on a network you trust."
			}

			PanelSwitchRow {
				label: "Window list through sudo"
				detail: "Runs sudo on the Mac with this password to read its window list"
				checked: draft.sudo
				onToggled: draft.sudo = !draft.sudo
			}

			Item {
				width: parent.width
				height: UiTheme.rowHeight

				PanelButton {
					anchors.left: parent.left
					anchors.leftMargin: UiTheme.rowInset
					anchors.verticalCenter: parent.verticalCenter
					kind: "flat"
					dim: true
					text: "Close"
					onClicked: root.close()
				}

				Row {
					anchors.right: parent.right
					anchors.rightMargin: UiTheme.rowInset
					anchors.verticalCenter: parent.verticalCenter
					spacing: root.gap

					PanelButton {
						kind: "outline"
						text: "Test"
						onClicked: root.test()
					}

					PanelButton {
						kind: "outline"
						visible: !draft.isNew
						text: "Remove"
						onClicked: root.remove()
					}

					PanelButton {
						kind: "primary"
						text: "Save"
						onClicked: root.save()
					}
				}
			}
		}

		Column {
			id: results

			width: parent.width
			visible: draft.open && (check.running || check.parts.length > 0 || check.outcome !== "")
			spacing: root.gap

			PanelSeparator {}

			PanelSectionHeader {
				x: UiTheme.rowInset
				width: parent.width - 2 * UiTheme.rowInset
				text: check.running ? "Testing " + draft.name + "\u2026" : "Test"
			}

			Column {
				width: parent.width

				Repeater {
					model: check.parts

					CheckPartRow {
						required property var modelData

						part: modelData
					}
				}
			}

			PanelText {
				x: UiTheme.rowInset
				width: parent.width - 2 * UiTheme.rowInset
				visible: check.outcome !== ""
				wrapMode: Text.WordWrap
				dim: true
				text: check.outcome
			}
		}
	}
}
