#pragma once

// The globals the compositor offers every client, sandboxed or not: the
// scenarios' and the unit tests' list of what has a policy besides the
// privileged ones (platform/sandbox.h). A global in neither is a protocol
// without a policy (docs/intents/platform/protocols.md).

#include <string_view>

inline constexpr std::string_view open_globals[] = {
	"wl_compositor",
	"wl_subcompositor",
	"wl_shm",
	"wl_seat",
	"wl_output",
	"wl_data_device_manager",
	"zwp_linux_dmabuf_v1",
	"xdg_wm_base",
	"xdg_wm_dialog_v1",
	"xdg_activation_v1",
	"xdg_session_manager_v1",
	"xdg_toplevel_icon_manager_v1",
	"zxdg_output_manager_v1",
	"zxdg_decoration_manager_v1",
	"org_kde_kwin_server_decoration_manager",
	"zwp_primary_selection_device_manager_v1",
	"wp_viewporter",
	"wp_fractional_scale_manager_v1",
	"wp_presentation",
	"wp_single_pixel_buffer_manager_v1",
	"wp_cursor_shape_manager_v1",
	"zwp_pointer_gestures_v1",
	"zwp_relative_pointer_manager_v1",
	"zwp_pointer_constraints_v1",
	"zwp_tablet_manager_v2",
	"zwp_text_input_manager_v3",
	"zwp_idle_inhibit_manager_v1",
	"ext_idle_notifier_v1",
};
