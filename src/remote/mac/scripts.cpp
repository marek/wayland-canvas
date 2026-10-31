#include "remote/mac/scripts.h"

#include <array>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "core/json.h"
#include "core/text.h"
#include "remote_mac_scripts.h"

namespace remote::mac {

namespace {

constexpr std::string_view interpreter = "osascript -l JavaScript -";
// In front of the interpreter, it runs in the console user's desktop session: `sudo -S` reads
// the password from the first line of standard input and `-p ''` keeps its prompt off the
// output.
constexpr std::string_view desktop_session = "sudo -S -p '' launchctl asuser \"$(id -u)\" ";

// A script is the shared reading of the windows, then what its own work needs.
std::span<const std::string_view> parts_of(Script script) {
	static constexpr std::array<std::string_view, 2> window_list{jxa::common, jxa::window_list};
	static constexpr std::array<std::string_view, 3> raise{jxa::common, jxa::ax, jxa::raise};
	static constexpr std::array<std::string_view, 3> close{jxa::common, jxa::ax, jxa::close};
	static constexpr std::array<std::string_view, 3> resize{jxa::common, jxa::ax, jxa::resize};
	static constexpr std::array<std::string_view, 2> app_icon{jxa::common, jxa::app_icon};
	switch (script) {
	case Script::window_list:
		return window_list;
	case Script::raise:
		return raise;
	case Script::close:
		return close;
	case Script::resize:
		return resize;
	case Script::app_icon:
		return app_icon;
	}
	return {};
}

Command command(Script script, std::string_view arguments, std::string_view sudo_password) {
	std::string line = std::format("{}{}{}", interpreter, arguments.empty() ? "" : " ", arguments);
	if (sudo_password.empty()) {
		return {std::move(line), script_source(script)};
	}
	return {std::string(desktop_session) + line,
		std::format("{}\n{}", sudo_password, script_source(script))};
}

// The words after the interpreter: the app, then each size. A bundle identifier is the Mac's
// own text, so it is quoted for the Mac's shell.
std::string app_icon_arguments(std::string_view app, std::span<const int> sizes) {
	std::string arguments(app);
	for (const int size : sizes) {
		arguments += std::format(" {}", size);
	}
	return arguments;
}

} // namespace

std::string_view script_name(Script script) {
	switch (script) {
	case Script::window_list:
		return "window-list";
	case Script::raise:
		return "raise";
	case Script::close:
		return "close";
	case Script::resize:
		return "resize";
	case Script::app_icon:
		return "app-icon";
	}
	return {};
}

std::string script_source(Script script) {
	std::string text = std::format("{}{}\n", marker_prefix, script_name(script));
	for (const std::string_view part : parts_of(script)) {
		text += part;
		text += '\n';
	}
	return text;
}

Command window_list_command(std::string_view sudo_password) {
	return command(Script::window_list, {}, sudo_password);
}

Command raise_command(int pid, std::int64_t window, std::string_view sudo_password) {
	return command(Script::raise, std::format("{} {}", pid, window), sudo_password);
}

Command close_command(int pid, std::int64_t window, std::string_view sudo_password) {
	return command(Script::close, std::format("{} {}", pid, window), sudo_password);
}

Command resize_command(int pid, std::int64_t window, int width, int height,
		std::string_view sudo_password) {
	return command(Script::resize, std::format("{} {} {} {}", pid, window, width, height),
		sudo_password);
}

Command app_icon_by_bundle_command(std::string_view bundle, std::span<const int> sizes) {
	return command(Script::app_icon, app_icon_arguments("bundle " + text::shell_quote(bundle), sizes), {});
}

Command app_icon_by_pid_command(int pid, std::span<const int> sizes) {
	return command(Script::app_icon, app_icon_arguments(std::format("pid {}", pid), sizes), {});
}

Reply parse_reply(std::string_view line) {
	GErrorPtr why;
	const JsonParserPtr parser = parse_json(line, &why);
	if (parser == nullptr) {
		return {false, std::format("the Mac's answer is not JSON ({})",
			why != nullptr ? why->message : "it is empty")};
	}
	JsonObject *answer = node_object(json_parser_get_root(parser.get()));
	JsonNode *ok = answer != nullptr ? json_object_get_member(answer, "ok") : nullptr;
	const bool boolean = ok != nullptr && json_node_get_node_type(ok) == JSON_NODE_VALUE
		&& json_node_get_value_type(ok) == G_TYPE_BOOLEAN;
	if (!boolean) {
		return {false, "the Mac's answer has no \"ok\" of true or false"};
	}
	if (json_node_get_boolean(ok)) {
		return {true, {}};
	}
	const char *reason = node_string(json_object_get_member(answer, "reason"));
	return {false, reason != nullptr && *reason != '\0' ? reason : "the Mac gave no reason"};
}

} // namespace remote::mac
