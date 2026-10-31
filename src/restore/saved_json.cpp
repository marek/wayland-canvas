#include "restore/saved_json.h"

#include <array>
#include <cmath>
#include <format>
#include <limits>

namespace restore {

namespace {

WindowMode read_mode(Fields &fields) {
	std::optional<WindowMode> mode = window_mode_named(fields.text("mode"));
	if (!mode.has_value()) {
		fields.fail("mode", "must be " + window_mode_choices());
		return WindowMode::normal;
	}
	return *mode;
}

SavedSeat read_seat(Fields &seat) {
	SavedSeat read;
	read.desktop = seat.integer("desktop", 1);
	read.slice.x0 = seat.real("x0", 0, 1);
	read.slice.y0 = seat.real("y0", 0, 1);
	read.slice.x1 = seat.real("x1", 0, 1);
	read.slice.y1 = seat.real("y1", 0, 1);
	if (read.slice.x0 >= read.slice.x1 || read.slice.y0 >= read.slice.y1) {
		seat.fail("x0", "the slice must have an area");
	}
	return read;
}

} // namespace

wlr_box read_box(Fields &fields, const char *name) {
	Fields box = fields.object(name);
	wlr_box read;
	read.x = box.integer("x");
	read.y = box.integer("y");
	read.width = box.integer("width", 1);
	read.height = box.integer("height", 1);
	return read;
}

void add_text(JsonBuilder *builder, const char *name, std::string_view value) {
	// A title is whatever bytes the client sent: invalid UTF-8 would write a
	// file that does not read back.
	std::string text{value};
	GCharPtr valid(g_utf8_make_valid(text.c_str(), static_cast<gssize>(text.size())));
	json_builder_set_member_name(builder, name);
	json_builder_add_string_value(builder, valid.get());
}

void add_flag(JsonBuilder *builder, const char *name, bool value) {
	json_builder_set_member_name(builder, name);
	json_builder_add_boolean_value(builder, value);
}

void add_real(JsonBuilder *builder, const char *name, double value) {
	json_builder_set_member_name(builder, name);
	json_builder_add_double_value(builder, value);
}

void add_whole(JsonBuilder *builder, const char *name, int64_t value) {
	json_builder_set_member_name(builder, name);
	json_builder_add_int_value(builder, value);
}

void add_box(JsonBuilder *builder, const char *name, const wlr_box &box) {
	json_builder_set_member_name(builder, name);
	json_builder_begin_object(builder);
	add_rect_members(builder, box.x, box.y, box.width, box.height);
	json_builder_end_object(builder);
}

void add_window(JsonBuilder *builder, const SavedWindow &window) {
	json_builder_begin_object(builder);
	add_text(builder, "appId", window.app_id);
	add_text(builder, "title", window.title);
	add_box(builder, "box", window.box);
	add_text(builder, "mode", window_mode_name(window.mode));
	add_flag(builder, "minimized", window.minimized);
	if (window.seat.has_value()) {
		json_builder_set_member_name(builder, "seat");
		json_builder_begin_object(builder);
		add_whole(builder, "desktop", window.seat->desktop);
		add_real(builder, "x0", window.seat->slice.x0);
		add_real(builder, "y0", window.seat->slice.y0);
		add_real(builder, "x1", window.seat->slice.x1);
		add_real(builder, "y1", window.seat->slice.y1);
		json_builder_end_object(builder);
	}
	add_flag(builder, "focused", window.focused);
	add_whole(builder, "process", static_cast<int64_t>(window.process));
	json_builder_end_object(builder);
}

std::string pretty_text(JsonBuilder *builder) {
	JsonNodePtr root(json_builder_get_root(builder));
	JsonGeneratorPtr generator(json_generator_new());
	json_generator_set_pretty(generator.get(), TRUE);
	json_generator_set_root(generator.get(), root.get());
	gsize length = 0;
	GCharPtr data(json_generator_to_data(generator.get(), &length));
	std::string text(data.get(), length);
	text += '\n';
	return text;
}

int64_t Fields::whole(const char *name, int64_t lowest, int64_t highest) {
	JsonNode *node = member(name);
	if (node == nullptr) {
		return 0;
	}
	if (json_node_get_node_type(node) != JSON_NODE_VALUE
			|| json_node_get_value_type(node) != G_TYPE_INT64) {
		fail(name, "must be a whole number");
		return 0;
	}
	int64_t value = json_node_get_int(node);
	if (value < lowest || value > highest) {
		fail(name, std::format("must be from {} to {}", lowest, highest));
		return 0;
	}
	return value;
}

int Fields::integer(const char *name, int lowest) {
	return static_cast<int>(whole(name, lowest, std::numeric_limits<int>::max()));
}

double Fields::real(const char *name, double lowest, double highest) {
	return number(name, lowest, highest, std::format("must be from {} to {}", lowest, highest));
}

double Fields::finite(const char *name) {
	return number(name, std::numeric_limits<double>::lowest(),
		std::numeric_limits<double>::max(), "must be a finite number");
}

double Fields::positive(const char *name) {
	double value = number(name, 0, std::numeric_limits<double>::max(),
		"must be a number above 0");
	if (value == 0) {
		fail(name, "must be a number above 0");
	}
	return value;
}

std::string Fields::text(const char *name) {
	JsonNode *node = member(name);
	if (node == nullptr) {
		return {};
	}
	const char *value = node_string(node);
	if (value == nullptr) {
		fail(name, "must be a string");
		return {};
	}
	return value;
}

bool Fields::flag(const char *name) {
	JsonNode *node = member(name);
	if (node == nullptr) {
		return false;
	}
	if (json_node_get_node_type(node) != JSON_NODE_VALUE
			|| json_node_get_value_type(node) != G_TYPE_BOOLEAN) {
		fail(name, "must be true or false");
		return false;
	}
	return json_node_get_boolean(node);
}

std::optional<bool> Fields::optional_flag(const char *name) {
	if (!has(name)) {
		return std::nullopt;
	}
	return flag(name);
}

Fields Fields::object(const char *name) {
	JsonNode *node = member(name);
	JsonObject *nested = node_object(node);
	if (node != nullptr && nested == nullptr) {
		fail(name, "must be an object");
	}
	return Fields(nested, std::format("{}{}.", where_, name), fault_);
}

bool Fields::has(const char *name) const {
	return object_ != nullptr && json_object_has_member(object_, name);
}

void Fields::fail(const char *name, std::string_view why) {
	if (fault_.empty()) {
		fault_ = std::format("{}{}: {}", where_, name, why);
	}
}

JsonNode *Fields::member(const char *name) {
	if (!fault_.empty()) {
		return nullptr;
	}
	if (!has(name)) {
		fail(name, "is missing");
		return nullptr;
	}
	return json_object_get_member(object_, name);
}

double Fields::number(const char *name, double lowest, double highest, std::string_view why) {
	JsonNode *node = member(name);
	if (node == nullptr) {
		return 0;
	}
	if (json_node_get_node_type(node) != JSON_NODE_VALUE
			|| (json_node_get_value_type(node) != G_TYPE_INT64
				&& json_node_get_value_type(node) != G_TYPE_DOUBLE)) {
		fail(name, "must be a number");
		return 0;
	}
	double value = json_node_get_double(node);
	if (!std::isfinite(value) || value < lowest || value > highest) {
		fail(name, why);
		return 0;
	}
	return value;
}

SavedWindow read_window(Fields &fields) {
	SavedWindow window;
	window.app_id = fields.text("appId");
	window.title = fields.text("title");
	window.box = read_box(fields, "box");
	window.mode = read_mode(fields);
	window.minimized = fields.flag("minimized");
	if (fields.has("seat")) {
		Fields seat = fields.object("seat");
		window.seat = read_seat(seat);
	}
	window.focused = fields.flag("focused");
	if (fields.has("process")) {
		window.process = static_cast<std::size_t>(
			fields.whole("process", 0, std::numeric_limits<int64_t>::max()));
	}
	return window;
}

} // namespace restore
