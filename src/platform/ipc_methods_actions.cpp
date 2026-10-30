#include <expected>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/server.h"
#include "platform/ipc_methods.h"
#include "platform/ipc_params.h"
#include "platform/ipc_server.h"

namespace {

// `action.run` only delivers the event: the action itself belongs to a plugin.
IpcServer::Reply action_run(Server &server, JsonObject *params) {
	constexpr std::string_view usage =
		"params: name must be a non-empty string, args an object";
	std::expected<std::optional<std::string>, std::string> name =
		opt_string(params, "name");
	if (!name.has_value() || !name->has_value() || (*name)->empty()) {
		return std::unexpected(std::string{usage});
	}
	std::string args_json = "{}";
	if (params != nullptr && json_object_has_member(params, "args")) {
		JsonNode *args = json_object_get_member(params, "args");
		if (node_object(args) == nullptr) {
			return std::unexpected(std::string{usage});
		}
		args_json = node_text(args);
	}
	server.ipc_events.emit_action(*(*name), args_json);
	return std::string{"true"};
}

// The asking way out, for the power panel: the state is saved, every window is
// asked to close and the session ends once none is left (core/quit.h).
// `reopen`, when given, is the next login's switch. `quit` is the immediate one.
IpcServer::Reply logout(Server &server, JsonObject *params) {
	std::optional<bool> reopen;
	if (params != nullptr && json_object_has_member(params, "reopen")) {
		std::expected<bool, std::string> on = req_bool(params, "reopen");
		if (!on.has_value()) {
			return std::unexpected(on.error());
		}
		reopen = *on;
	}
	server.quit.logout(reopen);
	return std::string{"true"};
}

// Save now: the live canvas becomes the saved session.
IpcServer::Reply session_save(Server &server) {
	std::expected<int64_t, std::string> saved = server.session_keeper.save_now();
	if (!saved.has_value()) {
		return std::unexpected(saved.error());
	}
	return object_text([&](JsonBuilder *builder) {
		json_builder_set_member_name(builder, "savedAt");
		json_builder_add_string_value(builder, restore::iso_time(*saved).c_str());
	});
}

} // namespace

void register_action_methods(IpcServer &ipc, Server &server) {
	ipc.register_method("logout",
		[&server](JsonObject *params) { return logout(server, params); });
	ipc.register_method("session.save", [&server](JsonObject *) { return session_save(server); });
	ipc.register_method("action.run",
		[&server](JsonObject *params) { return action_run(server, params); });
}
