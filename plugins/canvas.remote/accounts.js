.pragma library

// The accounts file's schema, a session's state file and the check's lines, and the
// words the page shows for them (docs/intents/apps/remote-desktops.md). Nothing here
// touches a file or an item: the store, the sessions and the form share one reading
// of each, and the rules are the session program's (src/remote/account.cpp).

var fileVersion = 1
var maxIdLength = 64
// What Apple's login carries of the user and of the password, each NUL-terminated in a
// 64-byte half of its credential block.
var maxLoginBytes = 63
var program = "wayland-canvas-remote"
var runningPhases = ["connecting", "connected"]

// What the form offers, in the order it shows. Windows machines are read from the file
// and named, but the form adds only the systems the session program serves.
var systems = [{id: "macos", label: "macOS"}]
var fileSystems = [{id: "macos"}, {id: "windows"}]
var systemNames = {macos: "macOS", windows: "Windows"}

// The systems the form offers, and the one an account read from the file already has.
function systemChoices(current) {
	if (systems.some(function(each) { return each.id === current })) {
		return systems
	}
	return systems.concat([{id: current, label: systemNames[current] || current}])
}

var windowChoices = [
	{id: "one-by-one", label: "One by one"},
	{id: "one-screen", label: "One screen"},
]
var connectionChoices = [{id: "ssh", label: "SSH"}, {id: "direct", label: "Direct"}]
var keyChoices = [
	{id: "alt-command", label: "Alt is Command"},
	{id: "ctrl-command", label: "Ctrl is Command"},
]

function words(choices) {
	return choices.map(function(choice) { return choice.id })
}

function listed(choices) {
	return words(choices).map(function(word) { return "\"" + word + "\"" }).join(" or ")
}

function blank() {
	return {
		id: "", name: "", system: "macos", address: "", user: "", password: "",
		windows: "one-by-one", connection: "ssh", keys: "alt-command",
		clipboard: true, sudo: false,
	}
}

// The file's own field set, in the order the contract writes it.
function entryOf(account) {
	return {
		id: account.id, name: account.name, system: account.system,
		address: account.address, user: account.user, windows: account.windows,
		connection: account.connection, keys: account.keys,
		clipboard: account.clipboard, sudo: account.sudo,
	}
}

var editable = ["name", "system", "address", "user", "windows", "connection", "keys",
	"clipboard", "sudo"]

// Whether the draft changes nothing of the saved account and carries no password.
function unchanged(draft, saved) {
	if (draft.password !== "") {
		return false
	}
	for (var i = 0; i < editable.length; i++) {
		if (draft[editable[i]] !== saved[editable[i]]) {
			return false
		}
	}
	return true
}

function validId(id) {
	return typeof id === "string" && id.length >= 1 && id.length <= maxIdLength
		&& /^[a-z0-9-]+$/.test(id)
}

// An id from a name: its letters and digits, lower case, joined by dashes, and a number
// after it when another account has taken it. The id is never made again.
function idFrom(name, taken) {
	var base = String(name).toLowerCase().replace(/[^a-z0-9]+/g, "-")
		.replace(/^-+|-+$/g, "").slice(0, maxIdLength - 6).replace(/-+$/, "")
	if (base === "") {
		base = "account"
	}
	var id = base
	for (var n = 2; taken.indexOf(id) >= 0; n++) {
		id = base + "-" + n
	}
	return id
}

function validHost(host) {
	return host !== "" && host.length <= 253 && /^[A-Za-z0-9]/.test(host)
		&& /^[A-Za-z0-9._-]+$/.test(host)
}

function validIpv4(text) {
	var parts = text.split(".")
	return parts.length === 4 && parts.every(function(part) {
		return /^[0-9]{1,3}$/.test(part) && Number(part) <= 255
	})
}

// An IPv6 address, with the zone after a '%' that a link-local address carries.
function validIpv6(text) {
	var percent = text.indexOf("%")
	if (percent >= 0) {
		if (!/^[A-Za-z0-9._-]+$/.test(text.slice(percent + 1))) {
			return false
		}
		text = text.slice(0, percent)
	}
	var halves = text.split("::")
	if (text === "" || halves.length > 2) {
		return false
	}
	var cut = function(part) { return part === "" ? [] : part.split(":") }
	var head = cut(halves[0])
	var tail = halves.length === 2 ? cut(halves[1]) : []
	var last = halves.length === 2 ? tail : head
	var groups = head.concat(tail)
	var count = 0
	for (var i = 0; i < groups.length; i++) {
		if (i === groups.length - 1 && last.length > 0 && groups[i].indexOf(".") >= 0) {
			if (!validIpv4(groups[i])) {
				return false
			}
			count += 2
		} else if (/^[0-9A-Fa-f]{1,4}$/.test(groups[i])) {
			count++
		} else {
			return false
		}
	}
	return halves.length === 2 ? count <= 7 : count === 8
}

function validPort(text) {
	return /^[0-9]+$/.test(text) && Number(text) >= 1 && Number(text) <= 65535
}

// A host name, an IPv4 or an IPv6 address, with an optional port: `host:port`,
// `[v6]:port`.
function validAddress(address) {
	if (address.charAt(0) === "[") {
		var close = address.indexOf("]")
		if (close < 0 || !validIpv6(address.slice(1, close))) {
			return false
		}
		var rest = address.slice(close + 1)
		return rest === "" || (rest.charAt(0) === ":" && validPort(rest.slice(1)))
	}
	if (address.split(":").length - 1 >= 2) {
		return validIpv6(address)
	}
	var colon = address.indexOf(":")
	var host = colon < 0 ? address : address.slice(0, colon)
	return validHost(host) && (colon < 0 || validPort(address.slice(colon + 1)))
}

// The bytes `text` takes in UTF-8.
function utf8Length(text) {
	var bytes = 0
	for (var i = 0; i < text.length; i++) {
		var code = text.charCodeAt(i)
		if (code < 0x80) {
			bytes += 1
		} else if (code < 0x800) {
			bytes += 2
		} else if (code >= 0xd800 && code <= 0xdbff && i + 1 < text.length) {
			bytes += 4 // a surrogate pair is one character
			i++
		} else {
			bytes += 3
		}
	}
	return bytes
}

// The sentence for a macOS login part Apple's login cannot carry, "" when it fits.
function loginPartProblem(what, text) {
	var bytes = utf8Length(text)
	return bytes > maxLoginBytes
		? "The " + what + " is " + bytes + " bytes in UTF-8: Apple's login carries at most "
			+ maxLoginBytes + "." : ""
}

// What is wrong with a draft the form is about to save; "" for nothing.
function problemWith(draft, isNew) {
	if (draft.name.trim() === "") {
		return "Give the account a name."
	}
	if (draft.address.trim() === "") {
		return "Give the machine's address."
	}
	if (!validAddress(draft.address.trim())) {
		return "The address is not a host name or an IP address, with an optional port."
	}
	if (draft.user.trim() === "") {
		return "Give the user to log in as."
	}
	if (isNew && draft.password === "") {
		return "Give the account's password: Screen Sharing needs one."
	}
	if (draft.system === "macos") {
		return loginPartProblem("user", draft.user.trim())
			|| loginPartProblem("password", draft.password)
	}
	return ""
}

// One account entry's fields, read in the contract's order; the first thing wrong stays.
function Fields(object) {
	this.object = object
	this.problem = ""
}

Fields.prototype.member = function(field) {
	var value = this.object[field]
	return value === null ? undefined : value
}

Fields.prototype.text = function(field) {
	if (this.problem !== "") {
		return ""
	}
	var value = this.member(field)
	if (value === undefined) {
		this.problem = "\"" + field + "\" is missing"
	} else if (typeof value !== "string") {
		this.problem = "\"" + field + "\" must be text"
	} else if (value === "") {
		this.problem = "\"" + field + "\" is empty"
	} else {
		return value
	}
	return ""
}

// A field naming one of `choices`; `fallback` when absent, and none means it is required.
Fields.prototype.choice = function(field, choices, fallback) {
	if (this.problem !== "") {
		return ""
	}
	var value = this.member(field)
	if (value === undefined && fallback !== undefined) {
		return fallback
	}
	if (value === undefined) {
		this.problem = "\"" + field + "\" is missing"
	} else if (words(choices).indexOf(value) < 0) {
		this.problem = "\"" + field + "\" must be " + listed(choices) + ", not \""
			+ value + "\""
	} else {
		return value
	}
	return ""
}

Fields.prototype.flag = function(field, fallback) {
	if (this.problem !== "") {
		return fallback
	}
	var value = this.member(field)
	if (value === undefined) {
		return fallback
	}
	if (typeof value !== "boolean") {
		this.problem = "\"" + field + "\" must be true or false"
		return fallback
	}
	return value
}

// {account} for a usable entry, else {id, reason}; `seen` holds the ids earlier entries took.
function readAccount(entry, number, seen) {
	var unusable = function(id, reason) {
		return {id: id, reason: validId(id) ? "account \"" + id + "\": " + reason
			: "account " + number + ": " + reason}
	}
	if (entry === null || typeof entry !== "object" || Array.isArray(entry)) {
		return unusable("", "it is not an object")
	}
	var fields = new Fields(entry)
	var id = fields.text("id")
	if (fields.problem !== "") {
		return unusable("", fields.problem)
	}
	if (!validId(id)) {
		return unusable(id, "\"id\" must be 1 to " + maxIdLength
			+ " of a to z, 0 to 9 and -, not \"" + id + "\"")
	}
	if (seen.indexOf(id) >= 0) {
		return unusable(id, "an earlier account has this id")
	}
	seen.push(id)
	var account = {
		id: id,
		name: fields.text("name"),
		system: fields.choice("system", fileSystems),
		address: fields.text("address"),
		user: fields.text("user"),
		windows: fields.choice("windows", windowChoices, "one-by-one"),
		connection: fields.choice("connection", connectionChoices, "ssh"),
		keys: fields.choice("keys", keyChoices, "alt-command"),
		clipboard: fields.flag("clipboard", true),
		sudo: fields.flag("sudo", false),
	}
	if (fields.problem !== "") {
		return unusable(id, fields.problem)
	}
	if (!validAddress(account.address)) {
		return unusable(id, "\"address\" is not a host name or an IP address, with an "
			+ "optional port: \"" + account.address + "\"")
	}
	return {account: account}
}

// The accounts file's text as the page holds it. `fault` is why the whole file cannot be
// read: the page then writes nothing over it. A missing or blank file has no accounts and
// nothing to lose. `entries` are the file's entries as written, so a write keeps the ones
// the page cannot use; each usable account carries its place in them as `index`.
function readFile(text) {
	var out = {data: {}, entries: [], accounts: [], problems: [], fault: ""}
	if (text.trim() === "") {
		return out
	}
	var data
	try {
		data = JSON.parse(text)
	} catch (e) {
		out.fault = "not valid JSON (" + e.message + ")"
		return out
	}
	if (data === null || typeof data !== "object" || Array.isArray(data)) {
		out.fault = "not a JSON object"
	} else if (data.version === undefined) {
		out.fault = "\"version\" is missing; this page reads version " + fileVersion
	} else if (data.version !== fileVersion) {
		out.fault = "it is version " + data.version + ", and this page reads version "
			+ fileVersion
	} else if (!Array.isArray(data.accounts)) {
		out.fault = "\"accounts\" is missing, or not a list"
	}
	if (out.fault !== "") {
		return out
	}
	out.data = data
	out.entries = data.accounts
	var seen = []
	for (var i = 0; i < data.accounts.length; i++) {
		var read = readAccount(data.accounts[i], i + 1, seen)
		if (read.account !== undefined) {
			read.account.index = i
			out.accounts.push(read.account)
		} else {
			out.problems.push({id: read.id, label: read.id !== "" ? read.id : "Account " + (i + 1),
				reason: read.reason})
		}
	}
	return out
}

// The ids every entry of the file holds, usable or not: a new id takes none of them.
function idsOf(entries) {
	return entries.map(function(entry) {
		return entry !== null && typeof entry === "object" && typeof entry.id === "string"
			? entry.id : ""
	})
}

// A session's state file: {phase, reason, pid}. No file, or text that is not a state, is
// "none". A connecting or connected state is only as good as its process: `alive(pid)`
// says whether that pid is a running session, and a state whose process is gone is ended.
function readState(text, alive) {
	var none = {phase: "none", reason: "", pid: 0}
	var data
	try {
		data = JSON.parse(text)
	} catch (e) {
		return none
	}
	if (data === null || typeof data !== "object" || typeof data.reason !== "string"
			|| typeof data.since !== "string" || !Number.isInteger(data.pid)
			|| ["connecting", "connected", "ended"].indexOf(data.state) < 0) {
		return none
	}
	var read = {phase: data.state, reason: data.reason, pid: data.pid}
	if (runningPhases.indexOf(read.phase) >= 0 && !alive(read.pid)) {
		read.phase = "ended"
		read.reason = "The session stopped"
	}
	return read
}

// Whether a /proc/<pid>/cmdline is one of the session program's own: its name is what the
// process was started as, so a pid another process took after the session ended is not.
function runsAs(cmdline) {
	var name = String(cmdline).split("\u0000")[0]
	return name.slice(name.lastIndexOf("/") + 1) === program
}

// The accounts whose windows a restore at login waits for, in file order. `waiting` is the
// compositor's list of app keys with a place left; an account's windows are the keys
// `<program>.<id>` and `<program>.<id>.<more>`, and an id holds no dot, so one account's id is
// never the start of another's.
function accountsWaitedFor(waiting, accounts) {
	return accounts.filter(function(account) {
		var key = program + "." + account.id
		return waiting.some(function(app) {
			return app === key || app.indexOf(key + ".") === 0
		})
	})
}

function phaseLabel(phase) {
	switch (phase) {
	case "connecting": return "Connecting"
	case "connected": return "Connected"
	case "ended": return "Ended"
	}
	return "Not connected"
}

// One line of `wayland-canvas-remote check`: the part's row, or null for a line that is not one.
function readPart(line) {
	var data
	try {
		data = JSON.parse(line)
	} catch (e) {
		return null
	}
	if (data === null || typeof data !== "object" || typeof data.part !== "string"
			|| typeof data.label !== "string" || typeof data.ok !== "boolean") {
		return null
	}
	return {
		part: data.part,
		label: data.label,
		ok: data.ok,
		skipped: data.skipped === true,
		detail: typeof data.detail === "string" ? data.detail : "",
		fix: typeof data.fix === "string" ? data.fix : "",
	}
}

function failedParts(parts) {
	return parts.filter(function(part) { return !part.ok && !part.skipped }).length
}

// What the check's outcome says once its process ended.
function checkOutcome(parts, code, stray) {
	if (parts.length === 0) {
		var why = stray !== "" ? ": " + stray : ""
		return program + " check ended with no result (exit " + code + ")" + why
	}
	var failed = failedParts(parts)
	if (failed === 0 && code === 0) {
		return "Every part passed."
	}
	if (failed === 0) {
		return "The check ended early (exit " + code + ")."
	}
	return failed + " of " + parts.length + (parts.length === 1 ? " part" : " parts") + " failed."
}

// What a failed `secret-tool` run says about the keyring: the password was not kept.
function keyringFault(stderr, started) {
	var line = String(stderr).trim().split("\n")[0]
	if (!started) {
		return "secret-tool is not installed, so the password was not kept."
	}
	if (/locked/i.test(line)) {
		return "The keyring is locked, so the password was not kept. Unlock it and save again."
	}
	if (/org\.freedesktop\.secrets|ServiceUnknown|not provided|timeout|timed out/i.test(line)) {
		return "No keyring is running (no Secret Service on the session bus), so the password "
			+ "was not kept. Start one and save again."
	}
	return "The keyring refused the password" + (line !== "" ? " (" + line + ")" : "")
		+ ", so it was not kept."
}

// What a failed `secret-tool clear` says: it exits 1 without a word when there was no
// password to clear, which is no fault.
function clearFault(stderr, started) {
	var line = String(stderr).trim().split("\n")[0]
	if (!started) {
		return "secret-tool is not installed, so the keyring was not cleared of its password."
	}
	if (line === "") {
		return ""
	}
	if (/locked/i.test(line)) {
		return "The keyring is locked, so its password for the account was not cleared."
	}
	if (/org\.freedesktop\.secrets|ServiceUnknown|not provided|timeout|timed out/i.test(line)) {
		return "No keyring is running, so its password for the account was not cleared."
	}
	return "The keyring did not clear its password for the account (" + line + ")."
}
