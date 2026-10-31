import QtQuick
import "."
import "accounts.js" as Accounts

// canvas.remote/connect, given {id}: connects the account as its row's Connect does,
// and starts nothing while the account is connecting or connected.
Item {
	id: root

	property var api: null

	RemoteSession {
		id: session
		api: root.api
	}

	function run(args) {
		if (args === null || args === undefined || !Accounts.validId(args.id)) {
			console.warn("[remote] connect needs the account's id as {\"id\": ...}")
			return
		}
		session.accountId = args.id
		session.connect()
	}
}
