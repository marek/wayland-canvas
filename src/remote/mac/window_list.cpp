#include "remote/mac/window_list.h"

#include <climits>
#include <cmath>
#include <format>
#include <set>

#include "core/json.h"

namespace remote::mac {

namespace {

// The first thing wrong with one object's members. Once something is, the reads that follow
// leave it alone, so the problem is the first in the order the members are read. Every member
// the script prints is required, but those read with `optional_flag`.
class Fields {
public:
	Fields(JsonObject *object, std::string where) : object_(object), where_(std::move(where)) {}

	const std::string &problem() const { return problem_; }

	std::string text(const char *field) {
		JsonNode *node = member(field);
		if (node == nullptr) {
			return {};
		}
		const char *value = node_string(node);
		if (value == nullptr) {
			fail_field(field, "must be text");
			return {};
		}
		return value;
	}

	std::int64_t integer(const char *field, std::int64_t least, std::int64_t most) {
		JsonNode *node = member(field);
		if (node == nullptr) {
			return least;
		}
		if (json_node_get_node_type(node) != JSON_NODE_VALUE
				|| json_node_get_value_type(node) != G_TYPE_INT64) {
			fail_field(field, "must be a whole number");
			return least;
		}
		const std::int64_t value = json_node_get_int(node);
		if (value < least || value > most) {
			fail_field(field, std::format("must be from {} to {}", least, most));
			return least;
		}
		return value;
	}

	double number(const char *field, double least, double most) {
		JsonNode *node = member(field);
		if (node == nullptr) {
			return 0;
		}
		const bool numeric = json_node_get_node_type(node) == JSON_NODE_VALUE
			&& (json_node_get_value_type(node) == G_TYPE_INT64
				|| json_node_get_value_type(node) == G_TYPE_DOUBLE);
		if (!numeric || !std::isfinite(json_node_get_double(node))) {
			fail_field(field, "must be a number");
			return 0;
		}
		const double value = json_node_get_double(node);
		if (value < least || value > most) {
			fail_field(field, std::format("must be from {:.0f} to {:.0f}", least, most));
			return 0;
		}
		return value;
	}

	bool flag(const char *field) {
		return boolean(member(field), field, false);
	}

	// A flag the object may leave out, which says `otherwise`; present, it is true or false.
	bool optional_flag(const char *field, bool otherwise) {
		JsonNode *node = problem_.empty() ? json_object_get_member(object_, field) : nullptr;
		return boolean(node, field, otherwise);
	}

	JsonArray *array(const char *field) {
		JsonNode *node = member(field);
		if (node == nullptr) {
			return nullptr;
		}
		JsonArray *value = node_array(node);
		if (value == nullptr) {
			fail_field(field, "must be a list");
		}
		return value;
	}

	void fail(const std::string &message) {
		if (problem_.empty()) {
			problem_ = where_ + message;
		}
	}

private:
	void fail_field(const char *field, std::string_view message) {
		fail(std::format("\"{}\" {}", field, message));
	}

	// `node` as true or false; `otherwise` for none.
	bool boolean(JsonNode *node, const char *field, bool otherwise) {
		if (node == nullptr) {
			return otherwise;
		}
		if (json_node_get_node_type(node) != JSON_NODE_VALUE
				|| json_node_get_value_type(node) != G_TYPE_BOOLEAN) {
			fail_field(field, "must be true or false");
			return otherwise;
		}
		return json_node_get_boolean(node);
	}

	// The member; absent or null is a problem, and so is any read after one.
	JsonNode *member(const char *field) {
		if (!problem_.empty()) {
			return nullptr;
		}
		JsonNode *node = json_object_get_member(object_, field);
		if (node == nullptr || json_node_get_node_type(node) == JSON_NODE_NULL) {
			fail_field(field, "is missing");
			return nullptr;
		}
		return node;
	}

	JsonObject *object_;
	std::string where_;
	std::string problem_;
};

// The object at `index`, or null when the element is something else.
JsonObject *object_at(JsonArray *entries, guint index) {
	return node_object(json_array_get_element(entries, index));
}

// The first thing wrong with the displays, or nothing when all are read into `list`.
std::string read_displays(JsonArray *entries, WindowList &list) {
	if (json_array_get_length(entries) > max_displays) {
		return std::format("{} displays: no more than {} are read", json_array_get_length(entries), max_displays);
	}
	std::set<int> seen;
	for (guint i = 0; i < json_array_get_length(entries); i++) {
		const std::string where = std::format("display {}: ", i + 1);
		JsonObject *object = object_at(entries, i);
		if (object == nullptr) {
			return where + "is not an object";
		}
		Fields fields(object, where);
		Display display;
		display.id = static_cast<int>(fields.integer("id", 1, INT_MAX));
		display.bounds.x = fields.number("x", -max_extent, max_extent);
		display.bounds.y = fields.number("y", -max_extent, max_extent);
		display.bounds.width = fields.number("width", -max_extent, max_extent);
		display.bounds.height = fields.number("height", -max_extent, max_extent);
		display.scale = fields.number("scale", 0, max_display_scale);
		display.main = fields.flag("main");
		if (fields.problem().empty() && display.bounds.empty()) {
			fields.fail("has no area");
		}
		if (fields.problem().empty() && display.scale <= 0) {
			fields.fail("\"scale\" must be above 0");
		}
		if (fields.problem().empty() && !seen.insert(display.id).second) {
			fields.fail(std::format("id {} is listed twice", display.id));
		}
		if (!fields.problem().empty()) {
			return fields.problem();
		}
		list.displays.push_back(display);
	}
	const auto mains = std::ranges::count_if(list.displays, &Display::main);
	if (!list.displays.empty() && mains != 1) {
		return std::format("{} displays are main, not one", mains);
	}
	return {};
}

// The first thing wrong with the windows, or nothing when all are read into `list`.
std::string read_windows(JsonArray *entries, WindowList &list) {
	if (json_array_get_length(entries) > max_windows) {
		return std::format("{} windows: no more than {} are read", json_array_get_length(entries), max_windows);
	}
	std::set<std::int64_t> seen;
	for (guint i = 0; i < json_array_get_length(entries); i++) {
		const std::string where = std::format("window {}: ", i + 1);
		JsonObject *object = object_at(entries, i);
		if (object == nullptr) {
			return where + "is not an object";
		}
		Fields fields(object, where);
		Window window;
		window.id = fields.integer("id", 0, UINT32_MAX);
		window.pid = static_cast<int>(fields.integer("pid", 0, INT_MAX));
		window.app = fields.text("app");
		window.bundle = fields.text("bundle");
		window.title = fields.text("title");
		window.bounds.x = fields.number("x", -max_extent, max_extent);
		window.bounds.y = fields.number("y", -max_extent, max_extent);
		window.bounds.width = fields.number("width", -max_extent, max_extent);
		window.bounds.height = fields.number("height", -max_extent, max_extent);
		window.layer = static_cast<int>(fields.integer("layer", INT_MIN, INT_MAX));
		window.onscreen = fields.optional_flag("onscreen", true);
		if (fields.problem().empty() && (window.bounds.width < 0 || window.bounds.height < 0)) {
			fields.fail("has a negative size");
		}
		if (fields.problem().empty() && !seen.insert(window.id).second) {
			fields.fail(std::format("id {} is listed twice", window.id));
		}
		if (!fields.problem().empty()) {
			return fields.problem();
		}
		list.windows.push_back(std::move(window));
	}
	return {};
}

std::unexpected<Refused> refuse(std::string reason) {
	return std::unexpected(Refused{std::move(reason)});
}

} // namespace

std::expected<WindowList, Refused> parse_window_list(std::string_view line) {
	GErrorPtr why;
	const JsonParserPtr parser = parse_json(line, &why);
	if (parser == nullptr) {
		return refuse(why != nullptr ? std::format("not valid JSON ({})", why->message)
			: "the line is empty");
	}
	JsonObject *root = root_object(parser);
	if (root == nullptr) {
		return refuse("not a JSON object");
	}
	Fields top(root, {});
	JsonArray *displays = top.array("displays");
	JsonArray *windows = top.array("windows");
	WindowList list;
	list.locked = top.flag("locked");
	if (!top.problem().empty()) {
		return refuse(top.problem());
	}
	if (std::string problem = read_displays(displays, list); !problem.empty()) {
		return refuse(std::move(problem));
	}
	if (std::string problem = read_windows(windows, list); !problem.empty()) {
		return refuse(std::move(problem));
	}
	return list;
}

} // namespace remote::mac
