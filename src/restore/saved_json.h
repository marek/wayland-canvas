#pragma once

#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"
#include "restore/saved_session.h"

// The JSON pieces the state files of restore at login share
// (restore/saved_session.h, restore/app_sessions.h): how a value is written,
// how every member of an object is read and checked, and how a saved window
// looks on the wire.
namespace restore {

void add_text(JsonBuilder *builder, const char *name, std::string_view value);
void add_flag(JsonBuilder *builder, const char *name, bool value);
void add_real(JsonBuilder *builder, const char *name, double value);
void add_whole(JsonBuilder *builder, const char *name, int64_t value);
void add_box(JsonBuilder *builder, const char *name, const wlr_box &box);

// The window as one object.
void add_window(JsonBuilder *builder, const SavedWindow &window);

template <typename Item, typename Add>
void add_list(JsonBuilder *builder, const char *name, const std::vector<Item> &items, Add add) {
	json_builder_set_member_name(builder, name);
	json_builder_begin_array(builder);
	for (const Item &item : items) {
		add(builder, item);
	}
	json_builder_end_array(builder);
}

// The document `builder` has built (its one object closed), one line per
// member: the files are read by people debugging a restore.
std::string pretty_text(JsonBuilder *builder);

// Reads the members of one object, checking each. The first member that is
// missing or wrong is written to `fault` and every read after it gives a
// default, so a reader checks `fault` once, when it has read what it needs.
class Fields {
public:
	Fields(JsonObject *object, std::string where, std::string &fault)
		: object_(object), where_(std::move(where)), fault_(fault) {}

	int64_t whole(const char *name, int64_t lowest, int64_t highest);
	int integer(const char *name, int lowest = std::numeric_limits<int>::min());
	// A number; the fault names what it must be when it is not finite or
	// lies outside [lowest, highest].
	double real(const char *name, double lowest, double highest);
	double finite(const char *name);
	// Above 0 and finite.
	double positive(const char *name);
	std::string text(const char *name);
	bool flag(const char *name);
	// A flag that may be absent.
	std::optional<bool> optional_flag(const char *name);

	// The nested object `name`, read under the same fault; an object that
	// may be absent says so through `has`.
	Fields object(const char *name);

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

	bool has(const char *name) const;

	// Records a fault the reader itself found in a value that has the right
	// type.
	void fail(const char *name, std::string_view why);

private:
	// The member, or null once a fault is recorded or when it is missing
	// (which is a fault).
	JsonNode *member(const char *name);
	double number(const char *name, double lowest, double highest, std::string_view why);

	JsonObject *object_;
	std::string where_;
	std::string &fault_;
};

// The box object `name` of `fields`: its size is at least 1x1.
wlr_box read_box(Fields &fields, const char *name);

// The window `fields` holds, every member checked. Its seat is checked for
// what the window alone shows; whether the desktop exists is for the reader
// that knows the desktops.
SavedWindow read_window(Fields &fields);

} // namespace restore
