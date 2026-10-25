#include "platform/sandbox.h"

#include <algorithm>
#include <array>

namespace sandbox {

namespace {

constexpr std::array<std::string_view, 18> privileged_list{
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

} // namespace

std::span<const std::string_view> privileged_interfaces() {
	return privileged_list;
}

bool privileged(std::string_view interface) {
	return std::ranges::find(privileged_list, interface) != privileged_list.end();
}

} // namespace sandbox
