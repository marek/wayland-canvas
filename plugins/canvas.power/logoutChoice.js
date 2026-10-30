.pragma library

// The next login's switch under the Log out question, "Reopen these windows
// next time" (docs/intents/workspace/restore-at-login.md): what it shows and
// what Log out is called with. `settings` is the settings.get answer (null
// until read) and `chosen` the switch as the user last turned it (null until
// then). Nothing here touches the panel, so it can be proven on its own.

// Without the settings the restore choice is not known: the question has no
// switch to show and Log out names no `reopen`, so the choice decides.
function known(settings) {
	return settings != null && settings.session !== undefined
}

// The switch starts on when the restore choice reopens at logout, and follows
// what the user turns it to.
function reopen(settings, chosen) {
	if (chosen !== null) {
		return chosen
	}
	return known(settings) && settings.session.restore === "logout"
}

// What `logout` is called with.
function params(settings, chosen) {
	return known(settings) ? {reopen: reopen(settings, chosen)} : undefined
}
