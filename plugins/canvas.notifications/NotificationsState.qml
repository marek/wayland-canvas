pragma Singleton

import QtQuick
import Quickshell.Services.Notifications

// The notification server and what it leaves behind: the popups on screen,
// the history the bar widget's panel lists and the silence switch, kept in the
// plugin's storage. If another server holds org.freedesktop.Notifications the
// shell runs on with no popups of its own (docs/intents/shell/notifications.md).
Item {
	id: root

	// {id, appName, summary, body, urgency, image, appIcon, actions:[{id,text}],
	//  time} — popups newest first, history newest first.
	property var popups: []
	property var history: []
	property bool silent: false

	property var api: null
	// The plugin's settings, live: a change from the settings window is
	// read by the next popup, the way the declared defaults are before the
	// first surface hands the api over.
	readonly property int popupSeconds: api !== null
		? api.plugin.settings.popupSeconds : 5
	readonly property bool criticalNeverExpires: api !== null
		? api.plugin.settings.criticalNeverExpires : true
	readonly property int maxPopups: api !== null
		? api.plugin.settings.maxPopups : 4
	readonly property int historyLimit: api !== null
		? api.plugin.settings.historyLimit : 50
	// The live Notification objects by id, kept out of the lists: a model
	// holding one dangles as soon as the sender closes it.
	property var live: ({})

	readonly property string storageName: "notifications.json"

	// The shell's one server, however many outputs it has: each output's
	// popups only draw what lands in `popups`.
	NotificationServer {
		keepOnReload: false
		imageSupported: true
		actionsSupported: true
		bodyMarkupSupported: true
		persistenceSupported: true

		onNotification: function(notification) {
			notification.tracked = true
			root.add(notification)
		}
	}

	function init(pluginApi) {
		if (api !== null) {
			return
		}
		api = pluginApi
		var stored = api.storage.read(storageName)
		if (stored != null) {
			silent = stored.silent === true
			history = stored.history != null ? stored.history : []
		}
	}

	function save() {
		if (api === null) {
			return
		}
		api.storage.write(storageName, {silent: silent, history: history})
	}

	function urgencyName(urgency) {
		if (urgency === NotificationUrgency.Critical) {
			return "critical"
		}
		if (urgency === NotificationUrgency.Low) {
			return "low"
		}
		return "normal"
	}

	// How long a popup stays, in milliseconds: the sender's own timeout
	// when it set one, else the setting; a critical notification waits for
	// the user. A sender's timeout arrives in seconds as a fraction and in
	// milliseconds as a whole number of them, so a value above a hundred
	// is read as milliseconds.
	function lifetime(entry) {
		if (entry.urgency === "critical" && criticalNeverExpires) {
			return 0
		}
		var told = entry.expireTimeout
		if (told > 0) {
			return Math.round(told > 100 ? told : told * 1000)
		}
		return popupSeconds * 1000
	}

	function add(notification) {
		var actions = []
		for (var i = 0; i < notification.actions.length; i++) {
			var action = notification.actions[i]
			actions.push({id: action.identifier, text: action.text})
		}
		var entry = {
			id: String(notification.id),
			appName: notification.appName,
			summary: notification.summary,
			body: notification.body,
			urgency: urgencyName(notification.urgency),
			image: notification.image,
			appIcon: notification.appIcon,
			actions: actions,
			expireTimeout: notification.expireTimeout,
			time: Date.now()
		}
		live[entry.id] = notification
		// The sender may close it at any time: it leaves the screen and is
		// let go of with the rest.
		notification.closed.connect(function(reason) { root.forget(entry.id) })
		remember(entry)
		if (silent) {
			release(entry.id, false)
			return
		}
		var next = [entry].concat(popups)
		while (next.length > maxPopups) {
			next.pop()
		}
		popups = next
	}

	function remember(entry) {
		var next = [entry].concat(history)
		while (next.length > historyLimit) {
			next.pop()
		}
		history = next
		save()
	}

	// A popup leaves the screen; the history keeps it.
	function hide(id) {
		var next = []
		for (var i = 0; i < popups.length; i++) {
			if (popups[i].id !== id) {
				next.push(popups[i])
			}
		}
		popups = next
	}

	// Lets go of the live notification: the sender is told it was dismissed
	// (by the user) or expired, and the server stops tracking it.
	function release(id, expired) {
		var notification = live[id]
		if (notification == null) {
			return
		}
		delete live[id]
		if (expired) {
			notification.expire()
		} else {
			notification.dismiss()
		}
	}

	// The user dismisses a popup.
	function dismiss(id) {
		hide(id)
		release(id, false)
	}

	// A popup's time is up.
	function expire(id) {
		hide(id)
		release(id, true)
	}

	function dismissNewest() {
		if (popups.length > 0) {
			dismiss(popups[0].id)
		}
	}

	function dismissAll() {
		var gone = popups
		popups = []
		for (var i = 0; i < gone.length; i++) {
			release(gone[i].id, false)
		}
	}

	function invoke(id, actionId) {
		var notification = live[id]
		hide(id)
		if (notification == null) {
			return
		}
		for (var i = 0; i < notification.actions.length; i++) {
			if (notification.actions[i].identifier === actionId) {
				notification.actions[i].invoke()
				break
			}
		}
		release(id, false)
	}

	// The sender closed the notification (or the server did): nothing of it
	// stays on screen or tracked.
	function forget(id) {
		delete live[id]
		hide(id)
	}

	function clearHistory() {
		history = []
		save()
	}

	function setSilent(value) {
		silent = value
		if (silent) {
			dismissAll()
		}
		save()
	}
}
