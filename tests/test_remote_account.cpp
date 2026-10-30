// Unit tests for src/remote/account.cpp: the accounts file the Remote page writes and the
// session program reads. Run via `meson test` (test 'remote-account').

#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include "check.h"
#include "remote/account.h"

namespace {

using unit::check;
using namespace remote;

// The required fields of an account named `id`; `more` adds members (a leading comma included).
std::string entry(std::string_view id, std::string_view more = {}) {
	return std::format(R"({{"id": "{0}", "name": "Mac {0}", "system": "macos",
		"address": "192.0.2.118", "user": "marek"{1}}})", id, more);
}

std::string file(std::string_view entries) {
	return std::format(R"({{"version": 1, "accounts": [{}]}})", entries);
}

// Reads one entry and expects it unusable; its reason.
std::string reason_of(std::string_view entry_text) {
	const Accounts accounts = read_accounts(file(entry_text));
	check(accounts.usable.empty(), std::format("{} is unusable", entry_text));
	check(accounts.unreadable.empty());
	if (accounts.unusable.size() != 1) {
		check(false, std::format("one reason for {}", entry_text));
		return {};
	}
	return accounts.unusable[0].reason;
}

// Each field's default, when the file leaves it out.
void test_defaults() {
	const Accounts accounts = read_accounts(file(entry("mac-mini")));
	check(accounts.unreadable.empty() && accounts.unusable.empty());
	check(accounts.usable.size() == 1);
	if (accounts.usable.size() != 1) {
		return;
	}
	const Account &account = accounts.usable[0];
	check(account.id == "mac-mini" && account.name == "Mac mac-mini");
	check(account.system == System::macos);
	check(account.address == "192.0.2.118" && account.user == "marek");
	check(account.windows == WindowMode::one_by_one);
	check(account.connection == Connection::ssh);
	check(account.keys == Keys::alt_command);
	check(account.clipboard);
	check(!account.sudo);
}

// Every value the table lists, set away from its default.
void test_every_value() {
	const Accounts accounts = read_accounts(file(entry("studio",
		R"(, "windows": "one-screen", "connection": "direct", "keys": "ctrl-command",
		"clipboard": false, "sudo": true)")
		+ ", " + R"({"id": "desk", "name": "Desk", "system": "windows", "address": "pc:3390",
		"user": "me", "windows": "one-by-one", "connection": "ssh", "keys": "alt-command",
		"clipboard": true, "sudo": false, "later": "ignored"})"));
	check(accounts.unusable.empty() && accounts.usable.size() == 2);
	if (accounts.usable.size() != 2) {
		return;
	}
	const Account &first = accounts.usable[0];
	check(first.windows == WindowMode::one_screen);
	check(first.connection == Connection::direct);
	check(first.keys == Keys::ctrl_command);
	check(!first.clipboard && first.sudo);
	const Account &second = accounts.usable[1];
	check(second.system == System::windows && second.address == "pc:3390");
	check(second.windows == WindowMode::one_by_one && second.clipboard && !second.sudo);
}

// A null member is a member that was left out.
void test_null_is_absent() {
	const Accounts accounts = read_accounts(file(entry("a", R"(, "keys": null)")));
	check(accounts.usable.size() == 1 && accounts.usable[0].keys == Keys::alt_command);
}

void test_missing_required_fields() {
	check(reason_of(R"({"name": "N", "system": "macos", "address": "h", "user": "u"})")
		== "account 1: \"id\" is missing");
	check(reason_of(R"({"id": "a", "system": "macos", "address": "h", "user": "u"})")
		== "account \"a\": \"name\" is missing");
	check(reason_of(R"({"id": "a", "name": "N", "address": "h", "user": "u"})")
		== "account \"a\": \"system\" is missing");
	check(reason_of(R"({"id": "a", "name": "N", "system": "macos", "user": "u"})")
		== "account \"a\": \"address\" is missing");
	check(reason_of(R"({"id": "a", "name": "N", "system": "macos", "address": "h"})")
		== "account \"a\": \"user\" is missing");
}

void test_empty_required_text() {
	check(reason_of(R"({"id": "a", "name": "", "system": "macos", "address": "h", "user": "u"})")
		== "account \"a\": \"name\" is empty");
	check(reason_of(R"({"id": "a", "name": "N", "system": "macos", "address": "", "user": "u"})")
		== "account \"a\": \"address\" is empty");
	check(reason_of(R"({"id": "a", "name": "N", "system": "macos", "address": "h", "user": ""})")
		== "account \"a\": \"user\" is empty");
}

void test_wrong_types() {
	check(reason_of(R"({"id": "a", "name": 5, "system": "macos", "address": "h", "user": "u"})")
		== "account \"a\": \"name\" must be text");
	check(reason_of(R"({"id": 7, "name": "N", "system": "macos", "address": "h", "user": "u"})")
		== "account 1: \"id\" must be text");
	check(reason_of(entry("a", R"(, "clipboard": "yes")"))
		== "account \"a\": \"clipboard\" must be true or false");
	check(reason_of(entry("a", R"(, "sudo": 1)"))
		== "account \"a\": \"sudo\" must be true or false");
	check(reason_of(entry("a", R"(, "keys": 2)")) == "account \"a\": \"keys\" must be text");
	check(reason_of("[]") == "account 1: it is not an object");
	check(reason_of("\"mac\"") == "account 1: it is not an object");
}

void test_unknown_values() {
	check(reason_of(R"({"id": "a", "name": "N", "system": "linux", "address": "h", "user": "u"})")
		== "account \"a\": \"system\" must be \"macos\" or \"windows\", not \"linux\"");
	check(reason_of(entry("a", R"(, "windows": "tiled")"))
		== "account \"a\": \"windows\" must be \"one-by-one\" or \"one-screen\", not \"tiled\"");
	check(reason_of(entry("a", R"(, "connection": "vpn")"))
		== "account \"a\": \"connection\" must be \"ssh\" or \"direct\", not \"vpn\"");
	check(reason_of(entry("a", R"(, "keys": "meta")"))
		== "account \"a\": \"keys\" must be \"alt-command\" or \"ctrl-command\", not \"meta\"");
	// the words are exact
	check(!reason_of(entry("a", R"(, "keys": "Alt-Command")")).empty());
}

void test_invalid_ids() {
	for (std::string_view id : {"Mac", "mac mini", "mac_mini", "../mac", "mac/mini", "mäc", ""}) {
		const std::string reason = reason_of(entry(id));
		check(reason.starts_with("account 1: \"id\" "), std::format("id '{}': {}", id, reason));
	}
	check(reason_of(entry(std::string(65, 'a'))).starts_with("account 1: \"id\" must be 1 to 64"));
	check(read_accounts(file(entry(std::string(64, 'a')))).usable.size() == 1);
	check(read_accounts(file(entry("a"))).usable.size() == 1);
	check(read_accounts(file(entry("0-9-a"))).usable.size() == 1);
	check(valid_id("mac-mini") && !valid_id("") && !valid_id("Mac") && !valid_id("a.b"));
	// the unusable entry keeps the id the file wrote
	const Accounts accounts = read_accounts(file(entry("Mac")));
	check(accounts.unusable.size() == 1 && accounts.unusable[0].id == "Mac");
}

void test_invalid_addresses() {
	for (std::string_view address : {"-oProxyCommand=x", "a b", "host:", "host:0", "host:65536",
			"host:abc", "[::1", "[::1]x", "[host]:22", "1.2.3.4:22:33", "[::1]:", "ho st:22",
			"host:22:", ":22", "[fe80::1%]:22"}) {
		const std::string reason = reason_of(std::format(R"({{"id": "a", "name": "N",
			"system": "macos", "address": "{}", "user": "u"}})", address));
		check(reason == std::format("account \"a\": \"address\" is not a host name or an IP "
			"address, with an optional port: \"{}\"", address), std::format("{}: {}", address,
			reason));
	}
}

void test_address_forms() {
	const auto endpoint = [](std::string_view address, int port = 22) {
		return parse_endpoint(address, port);
	};
	check(endpoint("mini.local") == Endpoint{"mini.local", 22});
	check(endpoint("mini.local", 5900) == Endpoint{"mini.local", 5900});
	check(endpoint("mini.local:2222") == Endpoint{"mini.local", 2222});
	check(endpoint("192.0.2.118") == Endpoint{"192.0.2.118", 22});
	check(endpoint("192.0.2.118:5901") == Endpoint{"192.0.2.118", 5901});
	check(endpoint("[fe80::1]:22") == Endpoint{"fe80::1", 22});
	check(endpoint("[::1]", 5900) == Endpoint{"::1", 5900});
	check(endpoint("[::1]:65535") == Endpoint{"::1", 65535});
	check(endpoint("::1", 5900) == Endpoint{"::1", 5900});
	check(endpoint("fe80::1%en0") == Endpoint{"fe80::1%en0", 22});
	check(endpoint("[fe80::1%en0]:2200") == Endpoint{"fe80::1%en0", 2200});
	check(endpoint("a_b-c.example", 1) == Endpoint{"a_b-c.example", 1});
	check(!endpoint("").has_value() && !endpoint("[]").has_value());
	check(!endpoint("-host").has_value() && !endpoint(".host").has_value());
	check(!endpoint(std::string(254, 'a')).has_value());

	Account account;
	check(default_port(account) == 22);
	account.connection = Connection::direct;
	check(default_port(account) == 5900);
	account.system = System::windows;
	check(default_port(account) == 3389);
	account.connection = Connection::ssh;
	check(default_port(account) == 3389);
}

void test_a_bad_account_hides_no_other() {
	const Accounts accounts = read_accounts(file(
		entry("first") + ", "
		+ R"({"id": "second", "name": "S", "system": "beos", "address": "h", "user": "u"})" + ", "
		+ R"({"name": "no id"})" + ", " + "7, null, " + entry("last")));
	check(accounts.unreadable.empty());
	check(accounts.usable.size() == 2);
	if (accounts.usable.size() == 2) {
		check(accounts.usable[0].id == "first" && accounts.usable[1].id == "last");
	}
	check(accounts.unusable.size() == 4);
	if (accounts.unusable.size() == 4) {
		check(accounts.unusable[0].id == "second");
		check(accounts.unusable[0].reason
			== "account \"second\": \"system\" must be \"macos\" or \"windows\", not \"beos\"");
		check(accounts.unusable[1].id.empty()
			&& accounts.unusable[1].reason == "account 3: \"id\" is missing");
		check(accounts.unusable[2].reason == "account 4: it is not an object");
		check(accounts.unusable[3].reason == "account 5: it is not an object");
	}
}

// The first entry to name an id keeps it, whatever else is wrong with it.
void test_duplicate_id() {
	const Accounts accounts = read_accounts(file(entry("mac") + ", " + entry("other") + ", "
		+ entry("mac", R"(, "keys": "ctrl-command")")));
	check(accounts.usable.size() == 2);
	check(accounts.usable[0].id == "mac" && accounts.usable[0].keys == Keys::alt_command);
	check(accounts.usable[1].id == "other");
	check(accounts.unusable.size() == 1);
	if (accounts.unusable.size() == 1) {
		check(accounts.unusable[0].id == "mac");
		check(accounts.unusable[0].reason == "account \"mac\": an earlier account has this id");
	}

	const Accounts broken_first = read_accounts(file(
		R"({"id": "mac", "name": "N"})" + std::string(", ") + entry("mac")));
	check(broken_first.usable.empty() && broken_first.unusable.size() == 2);
	if (broken_first.unusable.size() == 2) {
		check(broken_first.unusable[0].reason == "account \"mac\": \"system\" is missing");
		check(broken_first.unusable[1].reason == "account \"mac\": an earlier account has this id");
	}
}

void test_unreadable_files() {
	const auto unreadable = [](std::string_view text) {
		const Accounts accounts = read_accounts(text);
		check(accounts.usable.empty() && accounts.unusable.empty(), std::string(text));
		return accounts.unreadable;
	};
	check(unreadable("").starts_with("accounts.json: the file is empty"));
	check(unreadable("this is not JSON").starts_with("accounts.json: not valid JSON ("));
	check(unreadable("{\"version\": 1, \"accounts\": [").starts_with("accounts.json: not valid JSON"));
	check(unreadable("[]") == "accounts.json: not a JSON object");
	check(unreadable("{}") == "accounts.json: \"version\" is missing; this program reads version 1");
	check(unreadable(R"({"version": 2, "accounts": []})")
		== "accounts.json: it is version 2, and this program reads version 1");
	check(unreadable(R"({"version": "1", "accounts": []})")
		== "accounts.json: \"version\" must be 1");
	check(unreadable(R"({"version": 1})")
		== "accounts.json: \"accounts\" is missing, or not a list");
	check(unreadable(R"({"version": 1, "accounts": {}})")
		== "accounts.json: \"accounts\" is missing, or not a list");
	// a file with no accounts is a file that was read
	const Accounts none = read_accounts(R"({"version": 1, "accounts": []})");
	check(none.usable.empty() && none.unusable.empty() && none.unreadable.empty());
}

void test_find_account() {
	const Accounts accounts = read_accounts(file(entry("a") + ", " + entry("b")));
	check(find_account(accounts.usable, "b") == &accounts.usable[1]);
	check(find_account(accounts.usable, "a") == &accounts.usable[0]);
	check(find_account(accounts.usable, "c") == nullptr);
	check(find_account(accounts.usable, "") == nullptr);
	check(find_account({}, "a") == nullptr);
}

// $XDG_STATE_HOME when it is an absolute path, else $HOME/.local/state.
void test_path_rule() {
	constexpr const char *tail = "/wayland-canvas/plugins/canvas.remote/accounts.json";
	setenv("HOME", "/home/marek", 1);
	setenv("XDG_STATE_HOME", "/var/state", 1);
	check(accounts_path() == std::string("/var/state") + tail);
	unsetenv("XDG_STATE_HOME");
	check(accounts_path() == std::string("/home/marek/.local/state") + tail);
	setenv("XDG_STATE_HOME", "state", 1);
	check(accounts_path() == std::string("/home/marek/.local/state") + tail, "a relative path");
	setenv("XDG_STATE_HOME", "", 1);
	check(accounts_path() == std::string("/home/marek/.local/state") + tail, "an empty one");
	unsetenv("HOME");
	check(accounts_path().empty(), "no home either");
	setenv("HOME", "home", 1);
	check(accounts_path().empty(), "a relative home");
	setenv("XDG_STATE_HOME", "/var/state", 1);
	check(accounts_path() == std::string("/var/state") + tail, "no home needed");
}

} // namespace

int main() {
	test_defaults();
	test_every_value();
	test_null_is_absent();
	test_missing_required_fields();
	test_empty_required_text();
	test_wrong_types();
	test_unknown_values();
	test_invalid_ids();
	test_invalid_addresses();
	test_address_forms();
	test_a_bad_account_hides_no_other();
	test_duplicate_id();
	test_unreadable_files();
	test_find_account();
	test_path_rule();
	return unit::summary();
}
