#include "restore/saved_session.h"

#include <array>
#include <ctime>
#include <format>
#include <limits>
#include <set>

#include "core/json.h"
#include "restore/saved_json.h"

namespace restore {

namespace {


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
	return pretty_text(b);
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
	if (session.desktops.empty()) {
		top.fail("desktops", "must list at least one desktop");
	}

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
		SavedWindow window = read_window(fields);
		// An older file named no process: every window of its own, the safer guess until
		// the next save gives the real grouping.
		if (!fields.has("process")) {
			window.process = session.windows.size();
		}
		if (window.seat.has_value() && !numbers.contains(window.seat->desktop)) {
			fields.object("seat").fail("desktop",
				std::format("{} is no saved desktop", window.seat->desktop));
		}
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
