#include "restore/saved_session.h"

#include <array>
#include <cmath>
#include <ctime>
#include <format>
#include <limits>
#include <set>

#include "core/json.h"

namespace restore {

namespace {

constexpr std::array<std::string_view, 3> mode_names = {"normal", "maximized", "fullscreen"};

std::string_view mode_name(WindowMode mode) {
	return mode_names[static_cast<std::size_t>(mode)];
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

void add_desktop(JsonBuilder *builder, const SavedDesktop &desktop) {
	json_builder_begin_object(builder);
	add_whole(builder, "number", desktop.number);
	add_box(builder, "frame", desktop.frame);
	add_real(builder, "scale", desktop.scale);
	add_flag(builder, "tiling", desktop.tiling);
	json_builder_end_object(builder);
}

void add_view(JsonBuilder *builder, const SavedView &view) {
	json_builder_begin_object(builder);
	add_text(builder, "output", view.output);
	add_real(builder, "cx", view.camera.cx);
	add_real(builder, "cy", view.camera.cy);
	add_real(builder, "zoom", view.camera.zoom);
	json_builder_end_object(builder);
}

void add_window(JsonBuilder *builder, const SavedWindow &window) {
	json_builder_begin_object(builder);
	add_text(builder, "appId", window.app_id);
	add_text(builder, "title", window.title);
	add_box(builder, "box", window.box);
	add_text(builder, "mode", mode_name(window.mode));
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
	json_builder_end_object(builder);
}

template <typename Item, typename Add>
void add_list(JsonBuilder *builder, const char *name, const std::vector<Item> &items, Add add) {
	json_builder_set_member_name(builder, name);
	json_builder_begin_array(builder);
	for (const Item &item : items) {
		add(builder, item);
	}
	json_builder_end_array(builder);
}

// Reads the members of one object, checking each. The first member that is
// missing or wrong is written to `fault` and every read after it gives a
// default, so a reader checks `fault` once, when it has read what it needs.
class Fields {
public:
	Fields(JsonObject *object, std::string where, std::string &fault)
		: object_(object), where_(std::move(where)), fault_(fault) {}

	int64_t whole(const char *name, int64_t lowest, int64_t highest) {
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

	int integer(const char *name, int lowest = std::numeric_limits<int>::min()) {
		return static_cast<int>(whole(name, lowest, std::numeric_limits<int>::max()));
	}

	// A number; the fault names what it must be when it is not finite or
	// lies outside [lowest, highest].
	double real(const char *name, double lowest, double highest) {
		return number(name, lowest, highest, std::format("must be from {} to {}", lowest, highest));
	}

	double finite(const char *name) {
		return number(name, std::numeric_limits<double>::lowest(),
			std::numeric_limits<double>::max(), "must be a finite number");
	}

	// Above 0 and finite.
	double positive(const char *name) {
		double value = number(name, 0, std::numeric_limits<double>::max(),
			"must be a number above 0");
		if (value == 0) {
			fail(name, "must be a number above 0");
		}
		return value;
	}

	std::string text(const char *name) {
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

	bool flag(const char *name) {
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

	// A flag that may be absent.
	std::optional<bool> optional_flag(const char *name) {
		if (!has(name)) {
			return std::nullopt;
		}
		return flag(name);
	}

	// The nested object `name`, read under the same fault; an object that
	// may be absent says so through `has`.
	Fields object(const char *name) {
		JsonNode *node = member(name);
		JsonObject *nested = node_object(node);
		if (node != nullptr && nested == nullptr) {
			fail(name, "must be an object");
		}
		return Fields(nested, std::format("{}{}.", where_, name), fault_);
	}

	// The members of the array `name`, each an object; the fault names an
	// element that is none.
	template <typename Read>
	void objects(const char *name, Read read) {
		JsonNode *node = member(name);
		if (node == nullptr) {
			return;
		}
		JsonArray *array = node_array(node);
		if (array == nullptr) {
			fail(name, "must be a list");
			return;
		}
		for (unsigned i = 0; i < json_array_get_length(array) && fault_.empty(); i++) {
			std::string where = std::format("{}{}[{}]", where_, name, i);
			JsonObject *element = node_object(json_array_get_element(array, i));
			if (element == nullptr) {
				fault_ = std::format("{}: must be an object", where);
				return;
			}
			Fields fields(element, where + ".", fault_);
			read(fields);
		}
	}

	bool has(const char *name) const {
		return object_ != nullptr && json_object_has_member(object_, name);
	}

	// Records a fault the reader itself found in a value that has the right
	// type.
	void fail(const char *name, std::string_view why) {
		if (fault_.empty()) {
			fault_ = std::format("{}{}: {}", where_, name, why);
		}
	}

private:
	// The member, or null once a fault is recorded or when it is missing
	// (which is a fault).
	JsonNode *member(const char *name) {
		if (!fault_.empty()) {
			return nullptr;
		}
		if (!has(name)) {
			fail(name, "is missing");
			return nullptr;
		}
		return json_object_get_member(object_, name);
	}

	double number(const char *name, double lowest, double highest, std::string_view why) {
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

	JsonObject *object_;
	std::string where_;
	std::string &fault_;
};

wlr_box read_box(Fields &fields, const char *name) {
	Fields box = fields.object(name);
	wlr_box read;
	read.x = box.integer("x");
	read.y = box.integer("y");
	read.width = box.integer("width", 1);
	read.height = box.integer("height", 1);
	return read;
}

WindowMode read_mode(Fields &fields) {
	std::string name = fields.text("mode");
	for (std::size_t i = 0; i < mode_names.size(); i++) {
		if (mode_names[i] == name) {
			return static_cast<WindowMode>(i);
		}
	}
	fields.fail("mode", "must be normal, maximized or fullscreen");
	return WindowMode::normal;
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

std::string to_json(const SavedSession &session) {
	JsonBuilderPtr builder(json_builder_new());
	JsonBuilder *b = builder.get();
	json_builder_begin_object(b);
	add_whole(b, "version", format_version);
	add_whole(b, "savedAt", session.saved_at);
	if (session.reopen.has_value()) {
		add_flag(b, "reopen", *session.reopen);
	}
	add_list(b, "desktops", session.desktops, add_desktop);
	add_list(b, "views", session.views, add_view);
	add_list(b, "windows", session.windows, add_window);
	json_builder_end_object(b);
	JsonNodePtr root(json_builder_get_root(b));
	// One line per member: the file is read by people debugging a restore.
	JsonGeneratorPtr generator(json_generator_new());
	json_generator_set_pretty(generator.get(), TRUE);
	json_generator_set_root(generator.get(), root.get());
	gsize length = 0;
	GCharPtr data(json_generator_to_data(generator.get(), &length));
	std::string text(data.get(), length);
	text += '\n';
	return text;
}

std::expected<SavedSession, std::string> from_json(std::string_view text) {
	GErrorPtr reason;
	JsonParserPtr parser = parse_json(text, &reason);
	if (parser == nullptr) {
		return std::unexpected(reason != nullptr
			? std::format("not JSON: {}", reason->message) : std::string{"empty"});
	}
	JsonObject *root = root_object(parser);
	if (root == nullptr) {
		return std::unexpected(std::string{"the document must be an object"});
	}
	std::string fault;
	Fields top(root, {}, fault);
	SavedSession session;
	int64_t version = top.whole("version", 0, std::numeric_limits<int64_t>::max());
	if (fault.empty() && version != format_version) {
		top.fail("version", std::format("must be {}", format_version));
	}
	session.saved_at = top.whole("savedAt", 0, std::numeric_limits<int64_t>::max());
	session.reopen = top.optional_flag("reopen");

	std::set<int> numbers;
	top.objects("desktops", [&](Fields &fields) {
		SavedDesktop desktop;
		desktop.number = fields.integer("number", 1);
		desktop.frame = read_box(fields, "frame");
		desktop.scale = fields.positive("scale");
		desktop.tiling = fields.flag("tiling");
		if (!numbers.insert(desktop.number).second) {
			fields.fail("number", std::format("{} is the number of another desktop", desktop.number));
		}
		session.desktops.push_back(desktop);
	});

	std::set<std::string> outputs;
	top.objects("views", [&](Fields &fields) {
		SavedView view;
		view.output = fields.text("output");
		view.camera.cx = fields.finite("cx");
		view.camera.cy = fields.finite("cy");
		view.camera.zoom = fields.positive("zoom");
		if (view.output.empty()) {
			fields.fail("output", "must name an output");
		} else if (!outputs.insert(view.output).second) {
			fields.fail("output", std::format("{} has another view", view.output));
		}
		session.views.push_back(std::move(view));
	});

	int focused = 0;
	top.objects("windows", [&](Fields &fields) {
		SavedWindow window;
		window.app_id = fields.text("appId");
		window.title = fields.text("title");
		window.box = read_box(fields, "box");
		window.mode = read_mode(fields);
		window.minimized = fields.flag("minimized");
		if (fields.has("seat")) {
			Fields seat = fields.object("seat");
			window.seat = read_seat(seat);
			if (!numbers.contains(window.seat->desktop)) {
				seat.fail("desktop", std::format("{} is no saved desktop", window.seat->desktop));
			}
		}
		window.focused = fields.flag("focused");
		if (window.focused && ++focused > 1) {
			fields.fail("focused", "only one window has the focus");
		}
		session.windows.push_back(std::move(window));
	});

	if (!fault.empty()) {
		return std::unexpected(std::move(fault));
	}
	return session;
}

std::string iso_time(int64_t seconds) {
	time_t moment = static_cast<time_t>(seconds);
	tm local{};
	localtime_r(&moment, &local);
	std::array<char, 40> text{};
	strftime(text.data(), text.size(), "%Y-%m-%dT%H:%M:%S%z", &local);
	// %z has no colon in the offset; ISO 8601's extended form does.
	std::string out = text.data();
	out.insert(out.size() - 2, ":");
	return out;
}

} // namespace restore
