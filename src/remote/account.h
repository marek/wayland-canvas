#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The remote session program's accounts (docs/intents/apps/remote-desktops.md): the
// accounts file the Remote page writes and the session reads. Nothing here links wlroots.
namespace remote {

enum class System { macos, windows };
enum class WindowMode { one_by_one, one_screen };
enum class Connection { ssh, direct };
enum class Keys { alt_command, ctrl_command };

struct Account {
	std::string id;
	std::string name;
	System system = System::macos;
	// A host name, IPv4 or IPv6, with an optional port: host:port or [v6]:port
	std::string address;
	std::string user;
	WindowMode windows = WindowMode::one_by_one;
	Connection connection = Connection::ssh;
	Keys keys = Keys::alt_command;
	bool clipboard = true;
	bool sudo = false;

	bool operator==(const Account &) const = default;
};

// A machine to reach: the host without brackets, and the port.
struct Endpoint {
	std::string host;
	int port = 0;

	bool operator==(const Endpoint &) const = default;
};

// An account that cannot be used, and why. `id` is as the file wrote it, empty when the
// entry has none; `reason` is a sentence that names the entry.
struct Unusable {
	std::string id;
	std::string reason;

	bool operator==(const Unusable &) const = default;
};

// What accounts.json holds.
struct Accounts {
	// The accounts that can be used, in file order.
	std::vector<Account> usable;
	// The entries that cannot, in file order; the others still load.
	std::vector<Unusable> unusable;
	// Why the whole file gave no accounts (not this JSON); empty when it was read.
	std::string unreadable;
};

// `[a-z0-9-]{1,64}`: what an id may be, since it names a state file, a lock and a keyring item.
bool valid_id(std::string_view id);

// Reads accounts.json's text: a missing optional field takes its default; a missing
// required field, an unknown value or an id an earlier entry already has makes that one
// entry unusable.
Accounts read_accounts(std::string_view text);

// The account with `id`; null when there is none.
const Account *find_account(std::span<const Account> accounts, std::string_view id);

// The directory $XDG_STATE_HOME names, $HOME/.local/state when it is unset or not an absolute
// path; empty when $HOME is no absolute path either.
std::string state_home();

// $XDG_STATE_HOME/wayland-canvas/plugins/canvas.remote/accounts.json, by state_home's rule.
std::string accounts_path();

// The host and port `address` names, `default_port` where it names none; null when it is
// not a host name, an IPv4 or IPv6 address with an optional port. A host never starts with
// '-', so no address reads as an option of the program it is handed to.
std::optional<Endpoint> parse_endpoint(std::string_view address, int default_port);

// The port a session reaches when the address names none: SSH's for a connection through
// Remote Login, Screen Sharing's for a direct one, RDP's for a Windows machine.
int default_port(const Account &account);

} // namespace remote
