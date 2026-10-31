import QtQuick
import "."
import "accounts.js" as Accounts

// The reconnect at login (docs/intents/apps/remote-desktops.md): a part with no window, made with
// the shell. It asks the compositor for its state once; while a restore lasts it connects each
// account whose window the restore waits for, as the page's Connect does. A shell that starts, or
// reloads, after the restore ended connects nothing.
Item {
	id: root

	property var api: null

	RemoteSession {
		id: session
		api: root.api
	}

	function reconnect(state, error) {
		if (error !== null || state === null || !state.restore || state.restore.active !== true) {
			return
		}
		var file = Accounts.readFile(api.storage.readText("accounts.json"))
		var waited = Accounts.accountsWaitedFor(state.restore.waiting || [], file.accounts)
		for (var i = 0; i < waited.length; i++) {
			session.accountId = waited[i].id
			session.connect()
		}
	}

	Component.onCompleted: api.compositor.call("state", undefined, reconnect)
}
