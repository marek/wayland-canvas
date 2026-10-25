// Unit tests for src/platform/sandbox.cpp: the interfaces a client that
// connected through a security context never sees. Run via `meson test` (test
// 'sandbox').

#include <algorithm>
#include <format>
#include <string_view>

#include "check.h"
#include "open_globals.h"
#include "platform/sandbox.h"

namespace {

using unit::check;

// What a sandboxed client is never offered, by the policy in
// docs/intents/platform/protocols.md.
void the_privileged_interfaces_are_hidden() {
	constexpr std::string_view hidden[] = {
		"zwlr_screencopy_manager_v1",
		"zwlr_export_dmabuf_manager_v1",
		"ext_image_copy_capture_manager_v1",
		"ext_output_image_capture_source_manager_v1",
		"ext_foreign_toplevel_image_capture_source_manager_v1",
		"zwlr_data_control_manager_v1",
		"ext_data_control_manager_v1",
		"zwp_virtual_keyboard_manager_v1",
		"zwlr_foreign_toplevel_manager_v1",
		"ext_foreign_toplevel_list_v1",
		"zwlr_gamma_control_manager_v1",
		"zwlr_layer_shell_v1",
		"ext_session_lock_manager_v1",
		"zwp_input_method_manager_v2",
		"zwp_keyboard_shortcuts_inhibit_manager_v1",
		"wp_security_context_manager_v1",
		"zwlr_output_power_manager_v1",
		"zwlr_output_manager_v1",
	};
	for (std::string_view interface : hidden) {
		check(sandbox::privileged(interface), std::format("{} is privileged", interface));
	}
	check(sandbox::privileged_interfaces().size() == std::size(hidden),
		"and nothing else is on the list");
}

// What an application cannot do without.
void the_rest_is_offered() {
	for (std::string_view interface : open_globals) {
		check(!sandbox::privileged(interface), std::format("{} is offered", interface));
	}
	// The X server's shell is judged by who asks, not by the list.
	check(!sandbox::privileged(sandbox::xwayland_shell), "the Xwayland shell is not on the list");
	check(!sandbox::privileged(""), "an empty name is not privileged");
}

} // namespace

int main() {
	the_privileged_interfaces_are_hidden();
	the_rest_is_offered();
	return unit::summary();
}
