import QtQuick
import Quickshell.Io
import "accounts.js" as Accounts

// accounts.json in the plugin's storage (docs/intents/apps/remote-desktops.md): the
// accounts the page lists, the entries it cannot use and why, and the writes. The file is
// read again every second, so a hand edit shows while the page is open; a file that is not
// the accounts JSON is left as written, and nothing is saved over it.
Item {
	id: root

	required property var api

	property var accounts: []
	property var problems: []
	// Why the file as a whole cannot be read, "" for nothing.
	property string fault: ""

	// The file as last read: its top-level object, and every entry of its list as written.
	property var data: ({})
	property var entries: []
	property string text: ""
	property bool read: false

	readonly property string name: "accounts.json"

	FileView {
		id: file
		path: root.api.storage.dir + "/" + root.name
		blockLoading: true
		blockAllReads: true
		printErrors: false
	}

	Timer {
		interval: 1000
		running: true
		repeat: true
		onTriggered: root.follow()
	}

	function follow() {
		file.reload()
		take(file.text())
	}

	// Takes the file's text when it is not the text already held.
	function take(raw) {
		if (read && raw === text) {
			return
		}
		read = true
		text = raw
		var parsed = Accounts.readFile(raw)
		data = parsed.data
		entries = parsed.entries
		accounts = parsed.accounts
		problems = parsed.problems
		fault = parsed.fault
	}

	function find(id) {
		return accounts.find(function(account) { return account.id === id }) || null
	}

	// An id for a new account named `name`: free in the file, whether its holder is usable or not.
	function newId(name) {
		return Accounts.idFrom(name, Accounts.idsOf(entries))
	}

	function write(list) {
		var out = Object.assign({}, data)
		out.version = Accounts.fileVersion
		out.accounts = list
		api.storage.write(name, out)
		follow()
	}

	// Writes the account: its own entry replaced, or a new one added at the end; every
	// other entry stays as it was written. False when the file cannot be written over.
	function save(account) {
		if (fault !== "") {
			return false
		}
		var list = entries.slice()
		var at = Accounts.idsOf(list).indexOf(account.id)
		if (at >= 0) {
			list[at] = Accounts.entryOf(account)
		} else {
			list.push(Accounts.entryOf(account))
		}
		write(list)
		return true
	}

	function remove(id) {
		if (fault !== "") {
			return false
		}
		var list = entries.slice()
		var at = Accounts.idsOf(list).indexOf(id)
		if (at < 0) {
			return false
		}
		list.splice(at, 1)
		write(list)
		return true
	}

	Component.onCompleted: follow()
}
