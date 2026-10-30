#include "remote/account.h"

#include <arpa/inet.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <expected>
#include <format>
#include <set>

#include "core/json.h"

namespace remote {

namespace {

constexpr std::size_t max_id_length = 64;
constexpr std::size_t max_host_length = 253;
constexpr int max_port = 65535;
constexpr int ssh_port = 22;
constexpr int screen_sharing_port = 5900;
constexpr int rdp_port = 3389;
constexpr int version = 1;
constexpr std::string_view file_name = "accounts.json";

template <typename T>
struct Word {
	std::string_view text;
	T value;
};

constexpr std::array systems{
	Word{"macos", System::macos},
	Word{"windows", System::windows},
};
constexpr std::array window_modes{
	Word{"one-by-one", WindowMode::one_by_one},
	Word{"one-screen", WindowMode::one_screen},
};
constexpr std::array connections{
	Word{"ssh", Connection::ssh},
	Word{"direct", Connection::direct},
};
constexpr std::array key_layouts{
	Word{"alt-command", Keys::alt_command},
	Word{"ctrl-command", Keys::ctrl_command},
};

// The first thing wrong with one account's fields. Once something is, the reads that
// follow leave it alone, so the problem is the first in the order the fields are read.
class Fields {
public:
	explicit Fields(JsonObject *object) : object_(object) {}

	const std::string &problem() const { return problem_; }

	// A required text field.
	std::string text(const char *field) {
		const std::optional<std::string_view> value = member_text(field);
		if (!problem_.empty()) {
			return {};
		}
		if (!value.has_value()) {
			problem_ = std::format("\"{}\" is missing", field);
			return {};
		}
		if (value->empty()) {
			problem_ = std::format("\"{}\" is empty", field);
			return {};
		}
		return std::string(*value);
	}

	// A field naming one of `words`; `fallback` when it is absent, and when no word is
	// taken.
	template <typename T, std::size_t N>
	T choice(const char *field, const std::array<Word<T>, N> &words,
		std::optional<T> fallback = std::nullopt) {
		const std::optional<std::string_view> value = member_text(field);
		if (!problem_.empty()) {
			return words[0].value;
		}
		if (!value.has_value() && fallback.has_value()) {
			return *fallback;
		}
		if (!value.has_value()) {
			problem_ = std::format("\"{}\" is missing", field);
			return words[0].value;
		}
		for (const Word<T> &word : words) {
			if (word.text == *value) {
				return word.value;
			}
		}
		problem_ = std::format("\"{}\" must be {}, not \"{}\"", field, listed(words), *value);
		return words[0].value;
	}

	bool flag(const char *field, bool fallback) {
		if (!problem_.empty()) {
			return fallback;
		}
		JsonNode *node = member(field);
		if (node == nullptr) {
			return fallback;
		}
		if (json_node_get_node_type(node) != JSON_NODE_VALUE
				|| json_node_get_value_type(node) != G_TYPE_BOOLEAN) {
			problem_ = std::format("\"{}\" must be true or false", field);
			return fallback;
		}
		return json_node_get_boolean(node);
	}

private:
	// The member, null when it is absent or null.
	JsonNode *member(const char *field) const {
		JsonNode *node = json_object_get_member(object_, field);
		return node != nullptr && json_node_get_node_type(node) != JSON_NODE_NULL
			? node : nullptr;
	}

	std::optional<std::string_view> member_text(const char *field) {
		if (!problem_.empty()) {
			return std::nullopt;
		}
		JsonNode *node = member(field);
		if (node == nullptr) {
			return std::nullopt;
		}
		const char *value = node_string(node);
		if (value == nullptr) {
			problem_ = std::format("\"{}\" must be text", field);
			return std::nullopt;
		}
		return std::string_view(value);
	}

	template <typename T, std::size_t N>
	static std::string listed(const std::array<Word<T>, N> &words) {
		std::string list;
		for (const Word<T> &word : words) {
			list += std::format("{}\"{}\"", list.empty() ? "" : " or ", word.text);
		}
		return list;
	}

	JsonObject *object_;
	std::string problem_;
};

// `entry`'s account, or why it cannot be one. `seen` holds the ids earlier entries took.
std::expected<Account, Unusable> read_account(JsonNode *entry, std::size_t number,
	std::set<std::string> &seen) {
	const auto unusable = [number](std::string_view id, std::string_view reason) {
		return std::unexpected(Unusable{
			.id = std::string(id),
			.reason = valid_id(id) ? std::format("account \"{}\": {}", id, reason)
				: std::format("account {}: {}", number, reason),
		});
	};
	JsonObject *object = node_object(entry);
	if (object == nullptr) {
		return unusable("", "it is not an object");
	}
	Fields fields(object);
	Account account;
	account.id = fields.text("id");
	if (!fields.problem().empty()) {
		return unusable("", fields.problem());
	}
	if (!valid_id(account.id)) {
		return unusable(account.id, std::format("\"id\" must be 1 to {} of a to z, 0 to 9 and -, "
			"not \"{}\"", max_id_length, account.id));
	}
	if (!seen.insert(account.id).second) {
		return unusable(account.id, "an earlier account has this id");
	}
	account.name = fields.text("name");
	account.system = fields.choice("system", systems);
	account.address = fields.text("address");
	account.user = fields.text("user");
	account.windows = fields.choice("windows", window_modes,
		std::optional{WindowMode::one_by_one});
	account.connection = fields.choice("connection", connections,
		std::optional{Connection::ssh});
	account.keys = fields.choice("keys", key_layouts, std::optional{Keys::alt_command});
	account.clipboard = fields.flag("clipboard", true);
	account.sudo = fields.flag("sudo", false);
	if (!fields.problem().empty()) {
		return unusable(account.id, fields.problem());
	}
	if (!parse_endpoint(account.address, 0).has_value()) {
		return unusable(account.id, std::format("\"address\" is not a host name or an IP "
			"address, with an optional port: \"{}\"", account.address));
	}
	return account;
}

bool digits(std::string_view text) {
	return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

bool alnum(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool valid_host(std::string_view host) {
	return !host.empty() && host.size() <= max_host_length && alnum(host.front())
		&& std::ranges::all_of(host, [](char c) { return alnum(c) || c == '.' || c == '-' || c == '_'; });
}

// An IPv6 address, with the zone after a '%' that a link-local address carries.
bool valid_ipv6(std::string_view host) {
	const std::size_t percent = host.find('%');
	if (percent != std::string_view::npos) {
		const std::string_view zone = host.substr(percent + 1);
		if (zone.empty() || !std::ranges::all_of(zone, [](char c) {
				return alnum(c) || c == '.' || c == '-' || c == '_'; })) {
			return false;
		}
	}
	const std::string literal(host.substr(0, percent));
	in6_addr parsed{};
	return inet_pton(AF_INET6, literal.c_str(), &parsed) == 1;
}

// The directory `$XDG_STATE_HOME` names when it is absolute, else $HOME/.local/state.
std::string state_home() {
	if (const char *xdg = std::getenv("XDG_STATE_HOME"); xdg != nullptr && xdg[0] == '/') {
		return xdg;
	}
	if (const char *home = std::getenv("HOME"); home != nullptr && home[0] == '/') {
		return std::string(home) + "/.local/state";
	}
	return {};
}

} // namespace

bool valid_id(std::string_view id) {
	return !id.empty() && id.size() <= max_id_length && std::ranges::all_of(id, [](char c) {
		return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
	});
}

Accounts read_accounts(std::string_view text) {
	Accounts accounts;
	const auto unreadable = [&accounts](std::string reason) {
		accounts.unreadable = std::format("{}: {}", file_name, reason);
		return accounts;
	};
	GErrorPtr why;
	const JsonParserPtr parser = parse_json(text, &why);
	if (parser == nullptr) {
		return unreadable(why != nullptr ? std::format("not valid JSON ({})", why->message)
			: "the file is empty");
	}
	JsonObject *root = root_object(parser);
	if (root == nullptr) {
		return unreadable("not a JSON object");
	}
	JsonNode *version_node = json_object_get_member(root, "version");
	if (version_node == nullptr) {
		return unreadable(std::format("\"version\" is missing; this program reads version {}",
			version));
	}
	const bool integer = json_node_get_node_type(version_node) == JSON_NODE_VALUE
		&& json_node_get_value_type(version_node) == G_TYPE_INT64;
	if (!integer) {
		return unreadable(std::format("\"version\" must be {}", version));
	}
	if (json_node_get_int(version_node) != version) {
		return unreadable(std::format("it is version {}, and this program reads version {}",
			json_node_get_int(version_node), version));
	}
	JsonArray *entries = node_array(json_object_get_member(root, "accounts"));
	if (entries == nullptr) {
		return unreadable("\"accounts\" is missing, or not a list");
	}
	std::set<std::string> seen;
	for (guint i = 0; i < json_array_get_length(entries); i++) {
		std::expected<Account, Unusable> read = read_account(
			json_array_get_element(entries, i), i + 1, seen);
		if (read.has_value()) {
			accounts.usable.push_back(std::move(*read));
		} else {
			accounts.unusable.push_back(std::move(read.error()));
		}
	}
	return accounts;
}

const Account *find_account(std::span<const Account> accounts, std::string_view id) {
	const auto found = std::ranges::find(accounts, id, &Account::id);
	return found != accounts.end() ? &*found : nullptr;
}

std::string accounts_path() {
	const std::string base = state_home();
	return base.empty() ? std::string{}
		: base + "/wayland-canvas/plugins/canvas.remote/accounts.json";
}

std::optional<Endpoint> parse_endpoint(std::string_view address, int default_port) {
	std::string_view host = address;
	std::string_view port_text;
	bool has_port = false;
	if (address.starts_with('[')) {
		const std::size_t close = address.find(']');
		if (close == std::string_view::npos || !valid_ipv6(address.substr(1, close - 1))) {
			return std::nullopt;
		}
		host = address.substr(1, close - 1);
		const std::string_view rest = address.substr(close + 1);
		if (!rest.empty()) {
			if (rest.front() != ':') {
				return std::nullopt;
			}
			port_text = rest.substr(1);
			has_port = true;
		}
	} else if (std::ranges::count(address, ':') >= 2) {
		// an IPv6 address with no brackets cannot carry a port
		if (!valid_ipv6(address)) {
			return std::nullopt;
		}
	} else {
		const std::size_t colon = address.find(':');
		host = address.substr(0, colon);
		if (!valid_host(host)) {
			return std::nullopt;
		}
		if (colon != std::string_view::npos) {
			port_text = address.substr(colon + 1);
			has_port = true;
		}
	}
	int port = default_port;
	if (has_port) {
		if (!digits(port_text)) {
			return std::nullopt;
		}
		const auto [end, error] = std::from_chars(port_text.data(),
			port_text.data() + port_text.size(), port);
		if (error != std::errc{} || end != port_text.data() + port_text.size()
				|| port < 1 || port > max_port) {
			return std::nullopt;
		}
	}
	return Endpoint{.host = std::string(host), .port = port};
}

int default_port(const Account &account) {
	if (account.system == System::windows) {
		return rdp_port;
	}
	return account.connection == Connection::ssh ? ssh_port : screen_sharing_port;
}

} // namespace remote
