#include "restore/app_sessions.h"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <random>
#include <set>

#include "core/config.h"
#include "core/json.h"
#include "restore/saved_json.h"

namespace restore {

namespace {

// The version `to_json` writes and `app_sessions_from_json` reads.
constexpr int app_sessions_version = 1;

void add_toplevel(JsonBuilder *builder, const SavedToplevel &toplevel) {
	json_builder_begin_object(builder);
	add_text(builder, "name", toplevel.name);
	json_builder_set_member_name(builder, "window");
	add_window(builder, toplevel.window);
	json_builder_end_object(builder);
}

void add_session(JsonBuilder *builder, const AppSession &session) {
	json_builder_begin_object(builder);
	add_text(builder, "id", session.id);
	add_list(builder, "toplevels", session.toplevels, add_toplevel);
	json_builder_end_object(builder);
}

// Fails `name` of `fields` unless `value` is text a client may use.
void check_text(Fields &fields, const char *name, std::string_view value) {
	if (!valid_text(value)) {
		fields.fail(name, std::format("must be 1 to {} bytes of UTF-8",
			config::app_session_text_max_bytes));
	}
}

} // namespace

AppSessions::AppSessions(std::vector<AppSession> sessions) : sessions_(std::move(sessions)) {
	if (sessions_.size() > config::app_sessions_max) {
		sessions_.erase(sessions_.begin(), sessions_.end()
			- static_cast<std::ptrdiff_t>(config::app_sessions_max));
	}
	for (AppSession &session : sessions_) {
		trim_toplevels(session);
	}
}

const AppSession *AppSessions::find(std::string_view id) const {
	auto found = std::ranges::find(sessions_, id, &AppSession::id);
	return found != sessions_.end() ? &*found : nullptr;
}

const SavedToplevel *AppSessions::find_toplevel(std::string_view id,
		std::string_view name) const {
	const AppSession *session = find(id);
	if (session == nullptr) {
		return nullptr;
	}
	auto found = std::ranges::find(session->toplevels, name, &SavedToplevel::name);
	return found != session->toplevels.end() ? &*found : nullptr;
}

void AppSessions::use(std::string_view id) {
	open(id);
}

bool AppSessions::set_toplevel(std::string_view id, std::string_view name,
		const SavedWindow &window) {
	if (const SavedToplevel *known = find_toplevel(id, name); known != nullptr
			&& known->window == window) {
		return false;
	}
	AppSession &session = open(id);
	std::erase_if(session.toplevels,
		[name](const SavedToplevel &toplevel) { return toplevel.name == name; });
	session.toplevels.push_back({.name = std::string{name}, .window = window});
	trim_toplevels(session);
	return true;
}

bool AppSessions::rename_toplevel(std::string_view id, std::string_view from,
		std::string_view to) {
	if (from == to || find(id) == nullptr) {
		return false;
	}
	std::optional<SavedWindow> window;
	if (const SavedToplevel *known = find_toplevel(id, from)) {
		window = known->window;
	}
	bool dropped = remove_toplevel(id, from);
	dropped = remove_toplevel(id, to) || dropped;
	if (!window.has_value()) {
		return dropped;
	}
	AppSession &session = open(id);
	session.toplevels.push_back({.name = std::string{to}, .window = std::move(*window)});
	return true;
}

bool AppSessions::remove(std::string_view id) {
	return std::erase_if(sessions_,
		[id](const AppSession &session) { return session.id == id; }) != 0;
}

bool AppSessions::remove_toplevel(std::string_view id, std::string_view name) {
	auto session = std::ranges::find(sessions_, id, &AppSession::id);
	if (session == sessions_.end()) {
		return false;
	}
	return std::erase_if(session->toplevels,
		[name](const SavedToplevel &toplevel) { return toplevel.name == name; }) != 0;
}

AppSession &AppSessions::open(std::string_view id) {
	auto found = std::ranges::find(sessions_, id, &AppSession::id);
	if (found != sessions_.end()) {
		std::ranges::rotate(found, found + 1, sessions_.end());
	} else {
		sessions_.push_back({.id = std::string{id}, .toplevels = {}});
		if (sessions_.size() > config::app_sessions_max) {
			sessions_.erase(sessions_.begin());
		}
	}
	return sessions_.back();
}

void AppSessions::trim_toplevels(AppSession &session) {
	if (session.toplevels.size() > config::app_session_toplevels_max) {
		session.toplevels.erase(session.toplevels.begin(), session.toplevels.end()
			- static_cast<std::ptrdiff_t>(config::app_session_toplevels_max));
	}
}

bool valid_text(std::string_view text) {
	return !text.empty() && text.size() <= config::app_session_text_max_bytes
		&& g_utf8_validate(text.data(), static_cast<gssize>(text.size()), nullptr);
}

std::string new_session_id() {
	// 128 bits from the system's entropy: an id nobody else can guess.
	std::random_device entropy;
	std::array<uint32_t, 4> words{entropy(), entropy(), entropy(), entropy()};
	return std::format("{:08x}{:08x}{:08x}{:08x}", words[0], words[1], words[2], words[3]);
}

std::string to_json(const AppSessions &sessions) {
	JsonBuilderPtr builder(json_builder_new());
	JsonBuilder *b = builder.get();
	json_builder_begin_object(b);
	add_whole(b, "version", app_sessions_version);
	add_list(b, "sessions", sessions.all(), add_session);
	json_builder_end_object(b);
	return pretty_text(b);
}

std::expected<AppSessions, std::string> app_sessions_from_json(std::string_view text) {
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
	int64_t version = top.whole("version", 0, std::numeric_limits<int64_t>::max());
	if (fault.empty() && version != app_sessions_version) {
		top.fail("version", std::format("must be {}", app_sessions_version));
	}

	std::vector<AppSession> sessions;
	std::set<std::string> ids;
	top.objects("sessions", [&](Fields &fields) {
		AppSession session;
		session.id = fields.text("id");
		check_text(fields, "id", session.id);
		if (!ids.insert(session.id).second) {
			fields.fail("id", "another session has it");
		}
		std::set<std::string> names;
		fields.objects("toplevels", [&](Fields &entry) {
			SavedToplevel toplevel;
			toplevel.name = entry.text("name");
			check_text(entry, "name", toplevel.name);
			if (!names.insert(toplevel.name).second) {
				entry.fail("name", "another window of the session has it");
			}
			Fields window = entry.object("window");
			toplevel.window = read_window(window);
			session.toplevels.push_back(std::move(toplevel));
		});
		sessions.push_back(std::move(session));
	});
	if (!fault.empty()) {
		return std::unexpected(std::move(fault));
	}
	return AppSessions(std::move(sessions));
}

} // namespace restore
