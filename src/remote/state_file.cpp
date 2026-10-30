#include "remote/state_file.h"

#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <format>

#include "core/fs.h"
#include "core/json.h"
#include "remote/account.h"

namespace remote {

namespace {

constexpr std::string_view directory_name = "wayland-canvas-remote";
constexpr mode_t directory_mode = 0700;
constexpr std::size_t max_state_bytes = 64 * 1024;
constexpr std::string_view stopped_reason = "The session stopped";

struct Word {
	std::string_view text;
	State state;
};
constexpr std::array words{
	Word{"connecting", State::connecting},
	Word{"connected", State::connected},
	Word{"ended", State::ended},
};

std::string_view word_of(State state) {
	for (const Word &word : words) {
		if (word.state == state) {
			return word.text;
		}
	}
	return words[0].text;
}

// "2026-10-30T15:04:05Z"; null for anything else.
std::optional<std::chrono::sys_seconds> parse_since(std::string_view text) {
	int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
	char end = 0;
	const std::string copy(text);
	if (std::sscanf(copy.c_str(), "%4d-%2d-%2dT%2d:%2d:%2dZ%c", &year, &month, &day,
			&hour, &minute, &second, &end) != 6) {
		return std::nullopt;
	}
	const std::chrono::year_month_day date{std::chrono::year{year},
		std::chrono::month{static_cast<unsigned>(month)},
		std::chrono::day{static_cast<unsigned>(day)}};
	if (!date.ok() || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0
			|| second > 59 || text.size() != 20) {
		return std::nullopt;
	}
	return std::chrono::sys_days{date} + std::chrono::hours{hour} + std::chrono::minutes{minute}
		+ std::chrono::seconds{second};
}

} // namespace

std::string runtime_directory() {
	const char *runtime = std::getenv("XDG_RUNTIME_DIR");
	if (runtime == nullptr || runtime[0] != '/') {
		return {};
	}
	return std::format("{}/{}", runtime, directory_name);
}

bool make_runtime_directory(const std::string &directory) {
	const std::size_t slash = directory.rfind('/');
	if (slash != std::string::npos && slash > 0 && !fs::mkdir_p(directory.substr(0, slash))) {
		return false;
	}
	if (mkdir(directory.c_str(), directory_mode) != 0 && errno != EEXIST) {
		return false;
	}
	struct stat info{};
	if (stat(directory.c_str(), &info) != 0 || !S_ISDIR(info.st_mode)
			|| info.st_uid != geteuid()) {
		return false;
	}
	return (info.st_mode & 07777) == directory_mode
		|| chmod(directory.c_str(), directory_mode) == 0;
}

std::string state_path(const std::string &directory, std::string_view id) {
	return valid_id(id) ? std::format("{}/{}.json", directory, id) : std::string{};
}

std::string lock_path(const std::string &directory, std::string_view id) {
	return valid_id(id) ? std::format("{}/{}.lock", directory, id) : std::string{};
}

std::string state_text(const SessionState &state) {
	return object_text([&state](JsonBuilder *builder) {
		json_builder_set_member_name(builder, "state");
		json_builder_add_string_value(builder, std::string(word_of(state.state)).c_str());
		json_builder_set_member_name(builder, "reason");
		json_builder_add_string_value(builder, state.reason.c_str());
		json_builder_set_member_name(builder, "pid");
		json_builder_add_int_value(builder, state.pid);
		json_builder_set_member_name(builder, "since");
		json_builder_add_string_value(builder,
			std::format("{:%Y-%m-%dT%H:%M:%SZ}", state.since).c_str());
	});
}

std::optional<SessionState> parse_state(std::string_view text) {
	const JsonParserPtr parser = parse_json(text);
	JsonObject *object = root_object(parser);
	if (object == nullptr) {
		return std::nullopt;
	}
	const char *state_word = node_string(json_object_get_member(object, "state"));
	const char *reason = node_string(json_object_get_member(object, "reason"));
	const char *since = node_string(json_object_get_member(object, "since"));
	JsonNode *pid = json_object_get_member(object, "pid");
	if (state_word == nullptr || reason == nullptr || since == nullptr || pid == nullptr
			|| json_node_get_node_type(pid) != JSON_NODE_VALUE
			|| json_node_get_value_type(pid) != G_TYPE_INT64) {
		return std::nullopt;
	}
	SessionState state;
	bool known = false;
	for (const Word &word : words) {
		if (word.text == state_word) {
			state.state = word.state;
			known = true;
		}
	}
	const std::optional<std::chrono::sys_seconds> started = parse_since(since);
	if (!known || !started.has_value()) {
		return std::nullopt;
	}
	state.reason = reason;
	state.pid = static_cast<pid_t>(json_node_get_int(pid));
	state.since = *started;
	return state;
}

SessionState as_read(SessionState state, bool pid_alive) {
	if (state.state != State::ended && !pid_alive) {
		state.state = State::ended;
		state.reason = stopped_reason;
	}
	return state;
}

bool pid_alive(pid_t pid) {
	// EPERM: the process exists, and is another user's
	return pid > 0 && (kill(pid, 0) == 0 || errno == EPERM);
}

bool write_state(const std::string &directory, std::string_view id, const SessionState &state) {
	const std::string path = state_path(directory, id);
	return !path.empty() && make_runtime_directory(directory)
		&& fs::write_text_atomic(path, state_text(state) + "\n");
}

std::optional<SessionState> read_state(const std::string &directory, std::string_view id) {
	const std::string path = state_path(directory, id);
	if (path.empty()) {
		return std::nullopt;
	}
	const std::optional<std::string> text = fs::read_text_file(path, max_state_bytes);
	if (!text.has_value()) {
		return std::nullopt;
	}
	const std::optional<SessionState> state = parse_state(*text);
	return state.has_value() ? std::optional{as_read(*state, pid_alive(state->pid))}
		: std::nullopt;
}

} // namespace remote
