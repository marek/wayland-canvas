project(
	'wayland-canvas',
	'cpp',
	'c',
	# the git tag, or the VERSION file of a source tarball
	# (docs/intents/workspace/packaging.md)
	version: run_command('tools/version.sh', check: true).stdout().strip(),
	license: 'Apache-2.0',
	meson_version: '>=1.3.0',
	default_options: [
		'cpp_std=c++26',
		'cpp_eh=none',
		'cpp_rtti=false',
		'warning_level=3',
		'buildtype=debugoptimized',
	],
)

foreach lang : ['cpp', 'c']
	if meson.get_compiler(lang).get_id() != 'clang'
		error('wayland-canvas builds with LLVM: meson setup --wipe build --native-file toolchain/llvm.ini')
	endif
endforeach

add_project_arguments(
	'-DWLR_USE_UNSTABLE',
	'-Wno-unused-parameter',
	'-Wno-missing-field-initializers',
	language: 'cpp',
)

# Uses the system wlroots-0.20 when installed, otherwise builds the wrap in
# subprojects/ statically with only what this compositor needs.
wlroots = dependency(
	'wlroots-0.20',
	version: ['>=0.20.0', '<0.21.0'],
	fallback: 'wlroots',
	default_options: [
		'default_library=static',
		'examples=false',
		'renderers=gles2',
		'backends=drm,libinput',
		'xwayland=enabled',
		'session=enabled',
		'libliftoff=disabled',
	],
	include_type: 'system',
)
wayland_server = dependency('wayland-server', include_type: 'system')
wayland_scanner = dependency('wayland-scanner', native: true)
wayland_scanner_prog = find_program(
	wayland_scanner.get_variable('wayland_scanner'),
	native: true,
)
xkbcommon = dependency('xkbcommon', include_type: 'system')
pixman = dependency('pixman-1', include_type: 'system')
cairo = dependency('cairo', include_type: 'system')
pangocairo = dependency('pangocairo', include_type: 'system')
libinput = dependency('libinput', include_type: 'system')
libdrm = dependency('libdrm', include_type: 'system').partial_dependency(compile_args: true, includes: true)
librsvg = dependency('librsvg-2.0', include_type: 'system')
glib = dependency('glib-2.0', include_type: 'system')
gio = dependency('gio-2.0', include_type: 'system')
json_glib = dependency('json-glib-1.0', include_type: 'system')
sqlite3 = dependency('sqlite3', include_type: 'system')
# logind: `loginctl lock-session` and the sleep the lock is drawn before.
# Optional, so a machine without it still builds (it then has no triggers).
libsystemd = dependency('libsystemd', required: false, include_type: 'system')
add_project_arguments(
	'-DCANVAS_HAVE_LOGIND=' + (libsystemd.found() ? '1' : '0'),
	language: 'cpp',
)
# X11 applications through Xwayland: the X11 window manager is wlroots' own
# (its have_xwayland), and xcb is what this code needs on top of it.
if wlroots.get_variable(
	pkgconfig: 'have_xwayland',
	internal: 'have_xwayland',
) != 'true'
	error('wayland-canvas needs a wlroots built with Xwayland: install one that has it, or build the wlroots subproject with -Dwlroots:xwayland=enabled')
endif
xcb = dependency('xcb', include_type: 'system')

# What the compositor's core builds with, for it and everything linked to it.
core_deps = declare_dependency(
	dependencies: [wlroots, wayland_server, xkbcommon, pixman, cairo, pangocairo,
		librsvg, glib, gio, json_glib, libinput, libdrm, libsystemd, xcb],
)

protocol_headers = []
foreach xml : ['protocols/wlr-layer-shell-unstable-v1.xml',
		'protocols/wlr-output-power-management-unstable-v1.xml']
	protocol_headers += custom_target(
		xml.underscorify() + '_h',
		input: xml,
		output: '@BASENAME@-protocol.h',
		command: [wayland_scanner_prog, 'server-header', '@INPUT@', '@OUTPUT@'],
	)
endforeach

# Client-side protocol glue for the small test clients below.
wayland_client = dependency('wayland-client', include_type: 'system')
wl_protocol_dir = dependency('wayland-protocols').get_variable('pkgdatadir')
client_protocols = []
foreach xml : [
	wl_protocol_dir / 'staging/ext-session-lock/ext-session-lock-v1.xml',
	wl_protocol_dir / 'unstable/idle-inhibit/idle-inhibit-unstable-v1.xml',
	wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
	wl_protocol_dir / 'stable/tablet/tablet-v2.xml',
	wl_protocol_dir / 'unstable/pointer-gestures/pointer-gestures-unstable-v1.xml',
	wl_protocol_dir / 'unstable/xdg-decoration/xdg-decoration-unstable-v1.xml',
	wl_protocol_dir / 'stable/viewporter/viewporter.xml',
	wl_protocol_dir / 'staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml',
	wl_protocol_dir / 'staging/ext-image-capture-source/ext-image-capture-source-v1.xml',
	wl_protocol_dir / 'staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml',
	wl_protocol_dir / 'unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml',
	wl_protocol_dir / 'unstable/pointer-constraints/pointer-constraints-unstable-v1.xml',
	wl_protocol_dir / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml',
	wl_protocol_dir / 'staging/security-context/security-context-v1.xml',
	wl_protocol_dir / 'unstable/text-input/text-input-unstable-v3.xml',
	wl_protocol_dir / 'staging/xdg-toplevel-icon/xdg-toplevel-icon-v1.xml',
	wl_protocol_dir / 'staging/xdg-activation/xdg-activation-v1.xml',
	'protocols/input-method-unstable-v2.xml',
	'protocols/wlr-foreign-toplevel-management-unstable-v1.xml',
	'protocols/wlr-gamma-control-unstable-v1.xml',
	'protocols/wlr-layer-shell-unstable-v1.xml',
	'protocols/wlr-output-management-unstable-v1.xml',
	'protocols/wlr-output-power-management-unstable-v1.xml',
	'protocols/virtual-keyboard-unstable-v1.xml',
]
	client_protocols += custom_target(
		xml.underscorify() + '_client_h',
		input: xml,
		output: '@BASENAME@-client-protocol.h',
		command: [wayland_scanner_prog, 'client-header', '@INPUT@', '@OUTPUT@'],
	)
	client_protocols += custom_target(
		xml.underscorify() + '_client_c',
		input: xml,
		output: '@BASENAME@-protocol.c',
		command: [wayland_scanner_prog, 'private-code', '@INPUT@', '@OUTPUT@'],
	)
endforeach

# xdg-session-management-v1, which wlroots 0.20 has no helper for: the
# compositor serves it (server header, and the interface code both sides of
# the wire share) and the test client speaks it (client header).
session_management_xml = wl_protocol_dir / 'staging/xdg-session-management/xdg-session-management-v1.xml'
protocol_headers += custom_target(
	'xdg_session_management_h',
	input: session_management_xml,
	output: '@BASENAME@-protocol.h',
	command: [wayland_scanner_prog, 'server-header', '@INPUT@', '@OUTPUT@'],
)
client_protocols += custom_target(
	'xdg_session_management_client_h',
	input: session_management_xml,
	output: '@BASENAME@-client-protocol.h',
	command: [wayland_scanner_prog, 'client-header', '@INPUT@', '@OUTPUT@'],
)
session_management_code = custom_target(
	'xdg_session_management_c',
	input: session_management_xml,
	output: '@BASENAME@-protocol.c',
	command: [wayland_scanner_prog, 'private-code', '@INPUT@', '@OUTPUT@'],
)

# The session protocol's interface code refers to xdg-shell's interfaces, which
# the compositor otherwise takes from wlroots. A shared wlroots (a system one)
# keeps its protocol symbols hidden, so the compositor carries the code itself:
# libwayland matches interfaces by name. The static wlroots has the same
# definitions in an archive member the link then never pulls in.
xdg_shell_code = custom_target(
	'xdg_shell_interfaces_c',
	input: wl_protocol_dir / 'stable/xdg-shell/xdg-shell.xml',
	output: 'xdg-shell-interfaces.c',
	command: [wayland_scanner_prog, 'private-code', '@INPUT@', '@OUTPUT@'],
)

# Includes are written from src/ ("canvas/desktop.h").
src_inc = include_directories('src')

# Pure logic without wlroots, unit-tested on its own.
geometry_lib = static_library(
	'canvas-geometry',
	'src/core/geometry.cpp',
	include_directories: src_inc,
)
# Text and file helpers the compositor and the agent usage collector share.
text_lib = static_library(
	'canvas-text',
	'src/core/text.cpp',
	include_directories: src_inc,
)
fs_lib = static_library(
	'canvas-fs',
	'src/core/fs.cpp',
	include_directories: src_inc,
	dependencies: [glib, json_glib],
)
# Where the control socket is: the compositor binds it and its clients, the remote session
# program among them, find it by the same rule.
ipc_address_lib = static_library(
	'canvas-ipc-address',
	'src/platform/ipc_address.cpp',
	include_directories: src_inc,
)
desktop_entry_lib = static_library(
	'canvas-desktop-entry',
	'src/apps/desktop_entry.cpp',
	include_directories: src_inc,
	link_with: text_lib,
)

theme_prefs_lib = static_library(
	'canvas-theme-prefs',
	'src/core/theme_prefs.cpp',
	include_directories: src_inc,
	dependencies: [glib, gio],
)

# The capture toolbar's layout: a pure function of the output size, which the
# toolbar and the scenarios that click it both call.
capture_toolbar_layout_lib = static_library(
	'canvas-capture-toolbar-layout',
	'src/apps/capture_toolbar_layout.cpp',
	include_directories: src_inc,
	dependencies: core_deps,
)

# The window switcher's panel and how its selection moves: pure, unit-tested
# on its own.
switcher_layout_lib = static_library(
	'canvas-switcher-layout',
	'src/windows/switcher_layout.cpp',
	include_directories: src_inc,
	dependencies: core_deps,
)

session_bus_lib = static_library(
	'canvas-session-bus',
	'src/platform/session_bus.cpp',
	'src/platform/session_services.cpp',
	include_directories: src_inc,
)

# The interfaces a sandboxed client never sees: a list, unit-tested on its own.
sandbox_lib = static_library(
	'canvas-sandbox',
	'src/platform/sandbox.cpp',
	include_directories: src_inc,
)

# canvas.conf: the action registry, chords, parsing, resolution, the
# first-run template and the in-place edits settings.set makes.
settings_lib = static_library(
	'canvas-settings',
	'src/core/chord.cpp',
	'src/core/settings.cpp',
	'src/core/settings_file.cpp',
	include_directories: src_inc,
	dependencies: [xkbcommon],
)

# The keymap the [input] keyboard names compile to: pure xkbcommon, so the
# compositor's keyboards and the unit tests build the same one.
keymap_lib = static_library(
	'canvas-keymap',
	'src/input/keymap.cpp',
	include_directories: src_inc,
	dependencies: [xkbcommon],
)

# The night light's gamma ramp for a colour temperature: pure arithmetic,
# unit-tested on its own.
night_light_ramp_lib = static_library(
	'canvas-night-light-ramp',
	'src/platform/night_light_ramp.cpp',
	include_directories: src_inc,
	dependencies: [xkbcommon],
)

# The AI usage collector the agents panel's widget runs: pure logic over
# the tools' own records, unit-tested on its own, and a thin helper
# executable installed beside the compositor for the widget to run by
# name.
agent_usage_lib = static_library(
	'canvas-agent-usage',
	'src/shell/agent_usage.cpp',
	include_directories: src_inc,
	link_with: fs_lib,
	dependencies: [glib, json_glib, sqlite3],
)

agent_usage = executable(
	'wayland-canvas-agent-usage',
	'src/shell/agent_usage_main.cpp',
	include_directories: src_inc,
	link_with: agent_usage_lib,
	dependencies: [glib, json_glib, sqlite3],
	install: true,
)

# The shell's one file watcher, `wayland-canvas watch`: pure inotify, unit-tested
# on its own.
file_watch_lib = static_library(
	'canvas-file-watch',
	'src/shell/file_watch.cpp',
	include_directories: src_inc,
)

# Restore at login's saved session and the files that hold it: JSON and
# decisions with no live canvas, unit-tested on its own. The keeper and the
# snapshot, which read the canvas, are the core's.
restore_lib = static_library(
	'canvas-restore',
	'src/restore/app_session_store.cpp',
	'src/restore/app_sessions.cpp',
	'src/restore/saved_json.cpp',
	'src/restore/saved_session.cpp',
	'src/restore/session_holders.cpp',
	'src/restore/session_store.cpp',
	'src/restore/state_file.cpp',
	'src/restore/window_places.cpp',
	protocol_headers,
	include_directories: src_inc,
	link_with: fs_lib,
	dependencies: core_deps,
)

# The remote session program (docs/intents/apps/remote-desktops.md).
libsecret = dependency('libsecret-1', include_type: 'system')
# What the session program's top level holds, free of wlroots: the accounts file, a
# session's state file and lock, the keyring lookup, and what the session decides about
# input and the clipboard: the keys the Mac gets, where the pointer lands, when text moves.
remote_lib = static_library(
	'canvas-remote',
	'src/remote/account.cpp',
	'src/remote/clipboard_sync.cpp',
	'src/remote/key_mapper.cpp',
	'src/remote/keyring.cpp',
	'src/remote/pointer_mapper.cpp',
	'src/remote/session_id.cpp',
	'src/remote/session_lock.cpp',
	'src/remote/state_file.cpp',
	include_directories: src_inc,
	link_with: fs_lib,
	dependencies: [glib, gio, json_glib, libsecret, xkbcommon],
)

# Its RFB client: bytes in, bytes out, with no socket and no main loop;
# Apple's login on libcrypto and the zlib and ZRLE encodings on zlib.
libcrypto = dependency('libcrypto', include_type: 'system')
zlib = dependency('zlib', include_type: 'system')
remote_rfb_lib = static_library(
	'canvas-remote-rfb',
	'src/remote/rfb/apple_login.cpp',
	'src/remote/rfb/client.cpp',
	'src/remote/rfb/decoders.cpp',
	'src/remote/rfb/inflater.cpp',
	'src/remote/rfb/latin1.cpp',
	'src/remote/rfb/messages.cpp',
	'src/remote/rfb/zrle.cpp',
	include_directories: src_inc,
	dependencies: [libcrypto, zlib],
)

# Its Wayland side: the display on the glib main loop, toplevels, popups, the
# seat, the cursor and the clipboard, as one client of the compositor. It links
# no wlroots; the client protocol code it speaks is generated into it.
remote_wl_lib = static_library(
	'canvas-remote-wayland',
	'src/remote/wayland/app_session.cpp',
	'src/remote/wayland/clipboard.cpp',
	'src/remote/wayland/cursor_image.cpp',
	'src/remote/wayland/damage.cpp',
	'src/remote/wayland/display.cpp',
	'src/remote/wayland/keyboard.cpp',
	'src/remote/wayland/layout.cpp',
	'src/remote/wayland/picture.cpp',
	'src/remote/wayland/pipe_transfer.cpp',
	'src/remote/wayland/pointer.cpp',
	'src/remote/wayland/popup.cpp',
	'src/remote/wayland/scroll.cpp',
	'src/remote/wayland/seat.cpp',
	'src/remote/wayland/shm_buffer.cpp',
	'src/remote/wayland/surface_route.cpp',
	'src/remote/wayland/wayland_source.cpp',
	'src/remote/wayland/window.cpp',
	client_protocols,
	session_management_code,
	include_directories: src_inc,
	dependencies: [wayland_client, xkbcommon, glib],
)

# The Mac's side of a session: the five JXA scripts it runs over SSH, the window list the
# first prints, which of those windows become windows here, and the apps' icons it reads and
# keeps. The scripts are written into a header from src/remote/mac/scripts/.
fs = import('fs')
mac_script_text = configuration_data()
foreach name : ['common', 'window-list', 'ax', 'raise', 'close', 'resize', 'app-icon']
	mac_script_text.set(
		name.underscorify().to_upper(),
		fs.read('src/remote/mac/scripts' / name + '.js'),
	)
endforeach
mac_scripts_header = configure_file(
	input: 'src/remote/mac/scripts.h.in',
	output: 'remote_mac_scripts.h',
	configuration: mac_script_text,
)
remote_mac_lib = static_library(
	'canvas-remote-mac',
	'src/remote/mac/app_icon.cpp',
	'src/remote/mac/app_icons.cpp',
	'src/remote/mac/classification.cpp',
	'src/remote/mac/icon_cache.cpp',
	'src/remote/mac/scripts.cpp',
	'src/remote/mac/window_list.cpp',
	mac_scripts_header,
	include_directories: src_inc,
	link_with: [fs_lib, remote_lib, text_lib],
	dependencies: [glib, gio, json_glib],
)

# What a session decides about a Mac's windows one by one, with no glib and no Wayland: the
# arithmetic on pixel areas, each window's picture cut from the screen, what the compositor is
# told a window is, the input held until a window is in front, and which windows are minimized
# while the Mac has them off its screen. They read the window list's and the RFB client's value
# types, and link neither.
remote_windows_lib = static_library(
	'canvas-remote-windows',
	'src/remote/input_hold.cpp',
	'src/remote/off_screen_windows.cpp',
	'src/remote/pixel_journal.cpp',
	'src/remote/pixel_regions.cpp',
	'src/remote/popup_stacks.cpp',
	'src/remote/window_cut.cpp',
	'src/remote/window_identity.cpp',
	include_directories: src_inc,
	link_with: text_lib,
	dependencies: [xkbcommon],
)

# The session's and the check's parts that touch glib and the network but no Wayland: the ssh they
# run, its tunnel and commands, the Mac's address, the login and the window list as the check
# reads them, the notification and the state file's keeper.
remote_session_lib = static_library(
	'canvas-remote-session',
	'src/remote/address_check.cpp',
	'src/remote/check.cpp',
	'src/remote/check_text.cpp',
	'src/remote/children.cpp',
	'src/remote/ending_probe.cpp',
	'src/remote/line_command.cpp',
	'src/remote/login_probe.cpp',
	'src/remote/mac_commands.cpp',
	'src/remote/mac_shell.cpp',
	'src/remote/notifier.cpp',
	'src/remote/own_address.cpp',
	'src/remote/port_probe.cpp',
	'src/remote/rfb_link.cpp',
	'src/remote/screen_link.cpp',
	'src/remote/sentences.cpp',
	'src/remote/socket_transport.cpp',
	'src/remote/ssh_command.cpp',
	'src/remote/ssh_master.cpp',
	'src/remote/ssh_tunnel.cpp',
	'src/remote/state_reporter.cpp',
	'src/remote/stream_io.cpp',
	'src/remote/window_list_probe.cpp',
	include_directories: src_inc,
	link_with: [remote_lib, remote_rfb_lib, remote_mac_lib, text_lib, ipc_address_lib],
	dependencies: [glib, gio, json_glib],
)

# The session program, one process per account, installed beside the compositor. It links no
# wlroots; the client protocol code its window speaks is compiled into it as the test clients do.
wayland_canvas_remote = executable(
	'wayland-canvas-remote',
	'src/remote/clipboard_bridge.cpp',
	'src/remote/mac_popups.cpp',
	'src/remote/mac_windows.cpp',
	'src/remote/main.cpp',
	'src/remote/popup_place.cpp',
	'src/remote/remote_popup.cpp',
	'src/remote/remote_window.cpp',
	'src/remote/screen_window.cpp',
	'src/remote/session.cpp',
	'src/remote/surface_input.cpp',
	client_protocols,
	include_directories: src_inc,
	link_with: [remote_session_lib, remote_windows_lib, remote_wl_lib, remote_rfb_lib, remote_lib, fs_lib],
	dependencies: [glib, gio, json_glib, libcrypto, libsecret, wayland_client, xkbcommon, zlib],
	install: true,
)

core_lib = static_library(
	'canvas-core',
	files(
		'src/apps/apps.cpp',
		'src/apps/autostart.cpp',
		'src/apps/entry_lookup.cpp',
		'src/apps/icons.cpp',
		'src/apps/launcher.cpp',
		'src/apps/launcher_layout.cpp',
		'src/apps/capture_files.cpp',
		'src/apps/capture_geometry.cpp',
		'src/apps/capture_picker.cpp',
		'src/apps/capture_toolbar.cpp',
		'src/apps/capture_ui.cpp',
		'src/apps/clipboard_image.cpp',
		'src/apps/recorder.cpp',
		'src/apps/shot_taker.cpp',
		'src/apps/shot_thumbnail.cpp',
		'src/canvas/camera.cpp',
		'src/canvas/canvas.cpp',
		'src/canvas/desktop.cpp',
		'src/canvas/fullscreen_desktops.cpp',
		'src/canvas/overview.cpp',
		'src/canvas/overview_chrome.cpp',
		'src/core/conf_store.cpp',
		'src/core/process.cpp',
		'src/core/quit.cpp',
		'src/core/server.cpp',
		'src/input/bindings.cpp',
		'src/input/drag_and_drop.cpp',
		'src/input/gesture.cpp',
		'src/input/grab.cpp',
		'src/input/input.cpp',
		'src/input/input_method.cpp',
		'src/input/pointer_constraints.cpp',
		'src/input/pointer_router.cpp',
		'src/input/shortcut_capture.cpp',
		'src/input/shortcut_inhibit.cpp',
		'src/input/super_tap.cpp',
		'src/input/tablet.cpp',
		'src/input/touch.cpp',
		'src/input/x_input_gate.cpp',
		'src/platform/canvas_surfaces.cpp',
		'src/platform/ipc_client.cpp',
		'src/platform/ipc_events.cpp',
		'src/platform/ipc_methods.cpp',
		'src/platform/ipc_methods_actions.cpp',
		'src/platform/ipc_methods_capture.cpp',
		'src/platform/ipc_methods_settings.cpp',
		'src/platform/ipc_methods_state.cpp',
		'src/platform/ipc_methods_surfaces.cpp',
		'src/platform/ipc_methods_windows.cpp',
		'src/platform/ipc_params.cpp',
		'src/platform/ipc_server.cpp',
		'src/platform/ipc_state.cpp',
		'src/platform/image_capture.cpp',
		'src/platform/lock.cpp',
		'src/platform/logind.cpp',
		'src/platform/delay_lock.cpp',
		'src/platform/layer.cpp',
		'src/platform/layer_shell.cpp',
		'src/platform/night_light.cpp',
		'src/platform/output.cpp',
		'src/platform/output_config.cpp',
		'src/platform/output_power.cpp',
		'src/platform/outputs.cpp',
		'src/platform/portal_chooser.cpp',
		'src/platform/security_context.cpp',
		'src/platform/session_environment.cpp',
		'src/render/capture.cpp',
		'src/render/draw.cpp',
		'src/render/hint.cpp',
		'src/render/pass.cpp',
		'src/render/render.cpp',
		'src/render/text_cache.cpp',
		'src/restore/app_session_keeper.cpp',
		'src/restore/canvas_restore.cpp',
		'src/restore/relaunch.cpp',
		'src/restore/session_keeper.cpp',
		'src/restore/session_snapshot.cpp',
		'src/restore/window_restore.cpp',
		'src/restore/xdg_session.cpp',
		'src/restore/xdg_sessions.cpp',
		'src/restore/xdg_toplevel_session.cpp',
		'src/windows/decoration.cpp',
		'src/windows/focus.cpp',
		'src/windows/foreign_toplevel.cpp',
		'src/windows/icon_file.cpp',
		'src/windows/launches.cpp',
		'src/windows/placement.cpp',
		'src/windows/popup.cpp',
		'src/windows/switcher.cpp',
		'src/windows/toplevel_icon.cpp',
		'src/windows/view.cpp',
		'src/windows/view_x11.cpp',
		'src/windows/view_xdg.cpp',
		'src/windows/window_icon.cpp',
		'src/windows/xdg_shell.cpp',
		'src/windows/xwm.cpp',
	),
	session_management_code,
	xdg_shell_code,
	protocol_headers,
	include_directories: src_inc,
	link_with: [geometry_lib, desktop_entry_lib, theme_prefs_lib, session_bus_lib,
		sandbox_lib, settings_lib, keymap_lib, capture_toolbar_layout_lib, switcher_layout_lib,
		night_light_ramp_lib, fs_lib, file_watch_lib, restore_lib,
		text_lib, ipc_address_lib],
	dependencies: core_deps,
)

wayland_canvas = executable(
	'wayland-canvas',
	'src/main.cpp',
	protocol_headers,
	include_directories: src_inc,
	link_with: core_lib,
	dependencies: core_deps,
	install: true,
)

# The shell (the plugin host and its UI kit) and the built-in plugins, both
# found beside the binary in the build tree, and under
# <prefix>/share/wayland-canvas once installed.
install_subdir(
	'shell',
	install_dir: get_option('datadir') / 'wayland-canvas',
)
install_subdir(
	'plugins',
	install_dir: get_option('datadir') / 'wayland-canvas',
)

# What the distribution packages carry beyond the binary: the session file
# the display managers list, the default-session tool, the portals config
# that sends screen sharing to the wlroots backend, and that backend's
# config naming the compositor's picker as its chooser.
install_data(
	'packaging/wayland-canvas.desktop',
	install_dir: get_option('datadir') / 'wayland-sessions',
)
install_data(
	'packaging/wayland-canvas-portals.conf',
	install_dir: get_option('datadir') / 'xdg-desktop-portal',
)
install_data(
	'packaging/xdg-desktop-portal-wlr.conf',
	rename: 'wayland-canvas',
	install_dir: get_option('sysconfdir') / 'xdg' / 'xdg-desktop-portal-wlr',
)
# The lock screen's PAM service: the locker checks the password through it.
# The session's own systemd target: a login starts it, so
# graphical-session.target and XDG autostart come up with the compositor.
systemd = dependency('systemd', required: false)
systemd_user_dir = get_option('prefix') / 'lib/systemd/user'
if systemd.found()
	# under this build's prefix, not systemd's own: the same /usr/lib/systemd/user
	# for a /usr package, and inside the store path for a Nix build
	systemd_user_dir = systemd.get_variable(pkgconfig: 'systemduserunitdir',
		pkgconfig_define: ['prefix', get_option('prefix')])
endif
install_data(
	'packaging/systemd/wayland-canvas-session.target',
	install_dir: systemd_user_dir,
)
install_data(
	'packaging/pam.d/wayland-canvas',
	install_dir: get_option('sysconfdir') / 'pam.d',
)
install_data(
	'packaging/wayland-canvas-session',
	install_dir: get_option('bindir'),
	install_mode: 'rwxr-xr-x',
)

# ninja -C build package-arch / package-deb / packages — artifacts under
# dist/ at the repo root. tools/package.sh is the same thing without meson.
run_target(
	'package-arch',
	command: [find_program('tools/package-arch.sh'), meson.project_source_root() / 'dist'],
)
run_target(
	'package-deb',
	command: [find_program('tools/package-deb.sh'), meson.project_source_root() / 'dist'],
)
run_target(
	'packages',
	command: [find_program('tools/package.sh'), meson.project_source_root() / 'dist'],
)

# Unit tests: tests/test_<name>.cpp against the library it covers. The
# bindings test links the compositor's core: the runners are the code it
# joins to the registry, so it builds with what the scenarios build with.
test_env_vars = {'CANVAS_TMP': meson.project_source_root() / 'tmp'}
test_env = environment(test_env_vars)
unit_tests = {
	'geometry': {'link_with': geometry_lib},
	'capture-toolbar': {
		'link_with': capture_toolbar_layout_lib,
		'dependencies': core_deps,
	},
	'desktop-entry': {'link_with': desktop_entry_lib},
	'entry-lookup': {
		'sources': protocol_headers,
		'link_with': core_lib,
		'dependencies': core_deps,
	},
	'icons': {
		'sources': protocol_headers,
		'link_with': core_lib,
		'dependencies': core_deps,
	},
	'icon-folder': {
		'sources': protocol_headers,
		'link_with': core_lib,
		'dependencies': core_deps,
	},
	'autostart': {
		'sources': protocol_headers,
		'link_with': core_lib,
		'dependencies': core_deps,
	},
	'relaunch': {
		'sources': protocol_headers,
		'link_with': core_lib,
		'dependencies': core_deps,
	},
	'switcher-layout': {
		'link_with': switcher_layout_lib,
		'dependencies': core_deps,
	},
	'fs-text': {
		'link_with': [fs_lib, text_lib],
		'dependencies': [glib, json_glib],
	},
	'remote-account': {
		'link_with': remote_lib,
		'dependencies': [glib, json_glib],
	},
	'remote-clipboard': {'link_with': remote_lib},
	'remote-session-text': {
		'link_with': remote_session_lib,
		'dependencies': [glib, gio],
	},
	'remote-mac-commands': {
		'link_with': remote_session_lib,
		'dependencies': [glib, gio],
	},
	'remote-mac-shell': {
		'link_with': remote_session_lib,
		'dependencies': [glib, gio],
	},
	'remote-ending-probe': {
		'link_with': remote_session_lib,
		'dependencies': [glib, gio],
	},
	'remote-line-command': {
		'link_with': remote_session_lib,
		'dependencies': [glib, gio],
	},
	'remote-keys': {
		'link_with': remote_lib,
		'dependencies': [xkbcommon],
	},
	'remote-pointer': {'link_with': remote_lib},
	'remote-surface-input': {
		'sources': 'src/remote/surface_input.cpp',
		'link_with': remote_lib,
		'dependencies': [xkbcommon],
	},
	'remote-session-lock': {
		'link_with': remote_lib,
		'dependencies': [glib, json_glib],
	},
	'remote-session-id': {
		'link_with': remote_lib,
		'dependencies': [glib, json_glib],
	},
	'remote-state-file': {
		'link_with': remote_lib,
		'dependencies': [glib, json_glib],
	},
	'theme-prefs': {
		'link_with': theme_prefs_lib,
		'dependencies': [glib, gio],
	},
	'agent-usage': {
		'link_with': agent_usage_lib,
		'dependencies': [glib, json_glib, sqlite3],
	},
	'settings': {
		'link_with': settings_lib,
		'dependencies': [xkbcommon],
	},
	'keymap': {
		'link_with': [keymap_lib, settings_lib],
		'dependencies': [xkbcommon],
	},
	'bindings': {
		'sources': protocol_headers,
		'link_with': core_lib,
		'dependencies': core_deps,
	},
	'file-watch': {'link_with': file_watch_lib},
	'night-light-ramp': {'link_with': night_light_ramp_lib},
	'output-power-rules': {'link_with': []},
	'sandbox': {'link_with': sandbox_lib},
	'session-services': {'link_with': session_bus_lib},
	'session-bus': {'link_with': session_bus_lib},
	'session-store': {
		'sources': protocol_headers,
		'link_with': restore_lib,
		'dependencies': core_deps,
	},
	'app-sessions': {
		'sources': protocol_headers,
		'link_with': restore_lib,
		'dependencies': core_deps,
	},
	'window-places': {
		'sources': protocol_headers,
		'link_with': restore_lib,
		'dependencies': core_deps,
	},
	'remote-rfb': {
		'link_with': remote_rfb_lib,
		'dependencies': [libcrypto, zlib],
	},
	'remote-window-list': {
		'link_with': remote_mac_lib,
		'dependencies': [glib, json_glib],
	},
	'remote-app-icons': {
		'link_with': remote_mac_lib,
		'dependencies': [glib, gio, json_glib],
	},
	'remote-wayland': {'link_with': remote_wl_lib},
	'remote-popup-place': {
		'sources': 'src/remote/popup_place.cpp',
		'link_with': remote_wl_lib,
	},
	'remote-regions': {'link_with': remote_windows_lib},
	'remote-identity': {'link_with': remote_windows_lib},
	'remote-input-hold': {'link_with': remote_windows_lib},
	'remote-off-screen': {'link_with': remote_windows_lib},
	'remote-pixel-journal': {'link_with': remote_windows_lib},
	'remote-popup-stacks': {
		'link_with': [remote_windows_lib, remote_mac_lib],
		'dependencies': [glib, gio, json_glib],
	},
	'remote-window-cut': {
		'link_with': [remote_windows_lib, remote_mac_lib],
		'dependencies': [glib, gio, json_glib],
	},
}
foreach name, unit : unit_tests
	test(
		name,
		executable(
			'test-' + name,
			'tests/test_' + name.underscorify() + '.cpp',
			unit.get('sources', []),
			include_directories: src_inc,
			link_with: unit['link_with'],
			dependencies: unit.get('dependencies', []),
		),
		env: test_env,
		suite: 'unit',
	)
endforeach

# What every scenario and the media tour share (tests/harness/): the step
# driver, checks, scratch space, shots, fake devices, the control-socket
# client, child processes, the private buses and layout helpers.
harness_inc = include_directories('tests')
harness_lib = static_library(
	'canvas-harness',
	files(
		'tests/harness/bus.cpp',
		'tests/harness/check.cpp',
		'tests/harness/child.cpp',
		'tests/harness/control.cpp',
		'tests/harness/devices.cpp',
		'tests/harness/files.cpp',
		'tests/harness/image.cpp',
		'tests/harness/layout.cpp',
		'tests/harness/mac_log.cpp',
		'tests/harness/run.cpp',
		'tests/harness/selection.cpp',
		'tests/harness/steps.cpp',
	),
	protocol_headers,
	include_directories: [src_inc, harness_inc],
	link_with: core_lib,
	dependencies: core_deps,
)

# A test that cannot run here goes in `skipped`, with what it lacks; the end
# of this file registers it, so no run counts it as passed.
skipped = {}

# The remote session program's keyring lookup against its Secret Service stand-in
# (tests/scenarios/remote-standins/secret_service.py) on a private session bus: it needs
# dbus-daemon, secret-tool and the system python's dbus-python and PyGObject.
remote_keyring_lacks = []
foreach tool : ['dbus-daemon', 'secret-tool']
	if not find_program(tool, required: false).found()
		remote_keyring_lacks += tool + ' is not on PATH'
	endif
endforeach
standin_python = find_program('/usr/bin/python3', required: false)
if not standin_python.found()
	remote_keyring_lacks += '/usr/bin/python3 is not installed'
elif run_command(standin_python, '-c', 'import dbus, gi', check: false).returncode() != 0
	remote_keyring_lacks += '/usr/bin/python3 has no dbus-python and PyGObject'
endif
if remote_keyring_lacks.length() > 0
	skipped += {'remote-keyring': {'suite': 'unit', 'lack': '; '.join(remote_keyring_lacks)}}
else
	remote_keyring_env = environment(test_env_vars)
	remote_keyring_env.set(
		'CANVAS_SECRETS_STANDIN',
		meson.project_source_root() / 'tests/scenarios/remote-standins/secret_service.py',
	)
	remote_keyring_env.set('CANVAS_STANDIN_PYTHON', standin_python.full_path())
	test(
		'remote-keyring',
		executable(
			'test-remote-keyring',
			'tests/test_remote_keyring.cpp',
			include_directories: [src_inc, harness_inc],
			link_with: [remote_lib, harness_lib],
			dependencies: [glib, gio, libsecret],
		),
		env: remote_keyring_env,
		suite: 'unit',
		timeout: 60,
	)
endif

# The RFB client against the stand-in Mac (tests/scenarios/remote-standins/mac.py) over a real
# socket: it needs the system python's cryptography.
if not standin_python.found()
	skipped += {'remote-mac-standin': {'suite': 'unit', 'lack': '/usr/bin/python3 is not installed'}}
elif run_command(standin_python, '-c', 'import cryptography', check: false).returncode() != 0
	skipped += {'remote-mac-standin': {'suite': 'unit', 'lack': '/usr/bin/python3 has no cryptography'}}
else
	remote_mac_standin_env = environment(test_env_vars)
	remote_mac_standin_env.set(
		'CANVAS_MAC_STANDIN',
		meson.project_source_root() / 'tests/scenarios/remote-standins/mac.py',
	)
	remote_mac_standin_env.set('CANVAS_STANDIN_PYTHON', standin_python.full_path())
	test(
		'remote-mac-standin',
		executable(
			'test-remote-mac-standin',
			'tests/test_remote_mac_standin.cpp',
			include_directories: [src_inc, harness_inc],
			link_with: [remote_rfb_lib, harness_lib],
			dependencies: [libcrypto, zlib],
		),
		env: remote_mac_standin_env,
		suite: 'unit',
		timeout: 60,
	)
endif

# QML under Qt 6's qmltestrunner (the plain `qmltestrunner` is often Qt 5's): the notes' file
# format on a real TextEdit, the power panel's Log out switch, the Remote page's byte limit on
# the login's user and password, and the Mac's raise, close and resize scripts on a model of the
# Mac. The last reads the scripts' files, which Qt lets a QML file do only when asked.
qml_test_runner = find_program(
	'qmltestrunner6',
	'qmltestrunner-qt6',
	'/usr/lib/qt6/bin/qmltestrunner',
	'/usr/lib64/qt6/bin/qmltestrunner',
	required: false,
)
qml_tests = {
	'note-file': 'tests/test_note_file.qml',
	'logout-choice': 'tests/test_logout_choice.qml',
	'remote-login-limit': 'tests/test_remote_login_limit.qml',
	'remote-mac-scripts': 'tests/test_remote_mac_scripts.qml',
}
if qml_test_runner.found()
	qml_test_env = environment()
	qml_test_env.set('QT_QPA_PLATFORM', 'offscreen')
	qml_test_env.set('QML_XHR_ALLOW_FILE_READ', '1')
	foreach name, file : qml_tests
		test(
			name,
			qml_test_runner,
			args: ['-input', meson.project_source_root() / file],
			env: qml_test_env,
			suite: 'unit',
		)
	endforeach
else
	foreach name, file : qml_tests
		skipped += {name: {'suite': 'unit', 'lack': 'qmltestrunner for Qt 6 is not installed'}}
	endforeach
endif

# End-to-end scenarios: the real compositor on the headless backend, real foot clients, fake
# input devices, grim screenshots. They need a GPU render node at run time (headless GLES2)
# and foot and grim on PATH. The bar and session scenarios drive the shell against stand-in
# services, so they also need qs, a dbus-daemon, PipeWire's daemon and tools and the dbusmock
# environment the ensure script provisions under tmp/ at configure time; session also needs
# notify-send.
scenarios = ['gestures', 'input',
	'keyboard',
	'launcher', 'ipc', 'capture', 'lock',
	'nightlight', 'touch', 'viewgone', 'xwayland',
	'switcher',
	'toplevelicon',
	'moves',
	'boards', 'controls', 'dragdrop', 'twoscreens',
	'outputs',
	'lid',
	'shutdown',
	'quit',
	'quitstuck',
	'protocols',
	'savedstate',
	'restorecanvas',
	'restorewindows',
	'restoreprotocol',
	'remotewindow',
	'remotescreen',
	'remoterestore',
	'remotepagelive',
	'remotewindows',
	'remotepopups',
	'remoteoffscreen',
	'remotecheck',
	# adds the capture core, the capture protocols and the portal; skips its
	# portal phase itself when the tooling is missing
	'sharing', 'foreign', 'bar', 'session']
shell_tools = ['qs', 'dbus-daemon', 'pipewire', 'pw-dump', 'pw-cli', 'pw-metadata']
shell_scenarios = {'bar': [], 'session': ['notify-send']}
# Scenarios that run a private system bus of their own (the stand-in logind of
# the lid and of the shutdown) need a dbus-daemon, not the shell.
bus_scenarios = ['lid', 'shutdown']
# The session program and its check against the stand-in Mac, Secret Service and notification
# server: they need a dbus-daemon and what the stand-ins need of the system python.
remote_scenarios = ['remotescreen', 'remotewindows', 'remotepopups', 'remoteoffscreen', 'remoterestore', 'remotepagelive', 'remotecheck']
# The ones that run the real shell, for the plugin that reconnects and the page that connects.
remote_shell_scenarios = ['remoterestore', 'remotepagelive']
remote_scenario_lacks = remote_keyring_lacks
if remote_scenario_lacks.length() == 0 and run_command(standin_python, '-c', 'import cryptography', check: false).returncode() != 0
	remote_scenario_lacks += '/usr/bin/python3 has no cryptography'
endif
tools_found = {}
standins_checked = false
standins_py = ''
standins_error = ''
runnable = []
foreach scenario : scenarios
	needs = ['foot', 'grim']
	if shell_scenarios.has_key(scenario)
		needs += shell_tools + shell_scenarios[scenario]
	endif
	if bus_scenarios.contains(scenario) or remote_scenarios.contains(scenario)
		needs += ['dbus-daemon']
	endif
	# The restore at login and the Remote page run the shell.
	if remote_shell_scenarios.contains(scenario)
		needs += ['qs']
	endif
	missing = []
	foreach tool : needs
		if not tools_found.has_key(tool)
			tools_found += {tool: find_program(tool, required: false).found()}
		endif
		if not tools_found[tool]
			missing += tool
		endif
	endforeach
	lacks = []
	if missing.length() > 0
		lacks += 'not on PATH: ' + ', '.join(missing)
	endif
	if bus_scenarios.contains(scenario) and not libsystemd.found()
		lacks += 'libsystemd is not installed'
	endif
	if remote_scenarios.contains(scenario) and remote_scenario_lacks.length() > 0
		lacks += '; '.join(remote_scenario_lacks)
	endif
	if lacks.length() == 0 and shell_scenarios.has_key(scenario)
		if not standins_checked
			standins_checked = true
			standins = run_command('tests/scenarios/ensure-bar-standins.sh', check: false)
			if standins.returncode() == 0
				standins_py = standins.stdout().strip().split('\n')[-1]
			else
				standins_error = standins.stderr().strip().split('\n')[-1]
				if standins_error == ''
					standins_error = 'tests/scenarios/ensure-bar-standins.sh exited ' + standins.returncode().to_string()
				endif
			endif
		endif
		if standins_py == ''
			lacks += standins_error
		endif
	endif
	if lacks.length() > 0
		skipped += {scenario: {'suite': 'scenarios', 'lack': '; '.join(lacks)}}
	else
		runnable += scenario
	endif
endforeach
if runnable.length() > 0
	scenario_env = environment(test_env_vars)
	scenario_env.set('WAYLAND_CANVAS_BIN', wayland_canvas.full_path())
	# The source tree, for scenarios that install a shipped file as-is.
	scenario_env.set('CANVAS_SOURCE', meson.project_source_root())
	# The capture scenario's stand-in encoder: an ffmpeg that never reads
	# its input, put first on PATH for the recording it stalls.
	scenario_env.set(
		'CANVAS_RECORDER_STANDIN',
		meson.project_source_root() / 'tests/scenarios/recorder-standins/ffmpeg',
	)
	# A locker of the scenarios' own: no swaylock or hyprlock is needed to
	# prove the protocol.
	lock_client = executable(
		'lock-client',
		'tests/clients/lock-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_LOCK_CLIENT', lock_client.full_path())
	# A gamma-control client of the scenarios' own: no wlsunset or
	# gammastep is needed to prove the protocol.
	gamma_client = executable(
		'gamma-client',
		'tests/clients/gamma-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_GAMMA_CLIENT', gamma_client.full_path())
	# An output-power client of the scenarios' own: no wlopm or swayidle
	# is needed to prove the protocol.
	output_power_client = executable(
		'output-power-client',
		'tests/clients/output-power-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_OUTPUT_POWER_CLIENT', output_power_client.full_path())
	# A logind of the scenarios' own, on a private system bus: the lid and the
	# sleep and shutdown delays are proven without the machine's logind. Needs
	# sd-bus.
	if libsystemd.found()
		logind_standin = executable(
			'logind-standin',
			'tests/clients/logind-standin.c',
			c_args: ['-Wno-unused-parameter'],
			dependencies: [wayland_client, libsystemd],
		)
		scenario_env.set('CANVAS_LOGIND_STANDIN', logind_standin.full_path())
	endif
	# An output-management client of the scenarios' own, in place of wlr-randr.
	output_config_client = executable(
		'output-config-client',
		'tests/clients/output-config-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_OUTPUT_CONFIG_CLIENT', output_config_client.full_path())
	# A layer-shell client of the scenarios' own: a plugin's surface on the
	# canvas, mapped and pressed without the shell.
	layer_client = executable(
		'layer-client',
		'tests/clients/layer-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_LAYER_CLIENT', layer_client.full_path())
	# A window-cast client of the scenarios' own: it holds an
	# ext-image-copy-capture session of one window and copies its frames
	# until the compositor ends the session.
	cast_client = executable(
		'cast-client',
		'tests/clients/cast-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_CAST_CLIENT', cast_client.full_path())
	# A taskbar of the scenarios' own: it lists the windows through
	# wlr-foreign-toplevel-management and asks for changes to them, and what
	# the compositor publishes is asserted from its own stdout.
	foreign_client = executable(
		'foreign-client',
		'tests/clients/foreign-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_FOREIGN_CLIENT', foreign_client.full_path())
	# A touch, pointer and tablet-tool client of the scenarios' own:
	# what the compositor forwards of a touchscreen or pen is asserted
	# from its own stdout.
	touch_client = executable(
		'touch-client',
		'tests/clients/touch-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_TOUCH_CLIENT', touch_client.full_path())
	# A pointer-gestures client of the scenarios' own: a small layer-shell
	# square in the output's corner reports every swipe and pinch the
	# compositor forwards to it, so "forwarded to the client" is read from
	# what a client received.
	gesture_client = executable(
		'gesture-client',
		'tests/clients/gesture-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_GESTURE_CLIENT', gesture_client.full_path())
	# A many-windows client of the scenarios' own: dozens of small xdg
	# toplevels from one process, for what is only true of a crowded desktop.
	windows_client = executable(
		'windows-client',
		'tests/clients/windows-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_WINDOWS_CLIENT', windows_client.full_path())
	# A client of xdg-session-management-v1: one window named in a session,
	# asked back by name, reporting the session's events on stdout.
	session_client = executable(
		'session-client',
		'tests/clients/session-client.c',
		client_protocols,
		session_management_code,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_SESSION_CLIENT', session_client.full_path())
	# A client of the remote session's Wayland library: a remote_drawn or a
	# screen window with a known picture, popups, a cursor and the clipboard,
	# reporting every input event on stdout.
	remote_window_client = executable(
		'remote-window-client',
		'tests/clients/remote-window-client.cpp',
		client_protocols,
		include_directories: src_inc,
		link_with: remote_wl_lib,
		dependencies: [wayland_client, xkbcommon, glib],
	)
	scenario_env.set('CANVAS_REMOTE_WINDOW_CLIENT', remote_window_client.full_path())
	# The two halves of a drag and drop between clients: one starts a drag
	# with the serial of the press it was sent, the other takes the drop and
	# writes down what it received.
	drag_source_client = executable(
		'drag-source-client',
		'tests/clients/drag-source-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_DRAG_SOURCE_CLIENT', drag_source_client.full_path())
	drop_target_client = executable(
		'drop-target-client',
		'tests/clients/drop-target-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_DROP_TARGET_CLIENT', drop_target_client.full_path())
	# A window with a popup that SIGUSR1 opens and closes, reporting the
	# scale and the outputs the popup is told.
	popup_client = executable(
		'popup-client',
		'tests/clients/popup-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_POPUP_CLIENT', popup_client.full_path())
	# An X11 client of the scenarios' own: this machine has no xterm or
	# xeyes, and the X11 half must be proven by a real X client.
	x11_client = executable(
		'x11-client',
		'tests/clients/x11-client.c',
		c_args: ['-Wno-unused-parameter'],
		dependencies: [xcb],
	)
	scenario_env.set('CANVAS_X11_CLIENT', x11_client.full_path())
	# A seat client of the scenarios' own: it reports the keys and the pointer
	# that reach it and asks for keyboard-shortcuts-inhibit, pointer-constraints
	# and relative-pointer, so "the window got every key" and "the pointer held
	# still" are read from what it received.
	seat_client = executable(
		'seat-client',
		'tests/clients/seat-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_SEAT_CLIENT', seat_client.full_path())
	# An input method of the scenarios' own, the part of fcitx5 the relay
	# between a text input and the input method depends on: it takes the
	# keyboard while a text input is active, answers with a pre-edit string and
	# a commit, hands the other keys back through a virtual keyboard, and has a
	# popup surface.
	input_method_client = executable(
		'input-method-client',
		'tests/clients/input-method-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_INPUT_METHOD_CLIENT', input_method_client.full_path())
	# A sandbox engine of the scenarios' own: it makes a security context for a
	# socket of its own and lists the globals each side of it is offered.
	security_client = executable(
		'security-client',
		'tests/clients/security-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_SECURITY_CLIENT', security_client.full_path())
	# A client of xdg-toplevel-icon-v1: a window that gives itself an icon by
	# buffers or by name and changes it on a signal, reporting the sizes the
	# compositor draws.
	icon_client = executable(
		'icon-client',
		'tests/clients/icon-client.c',
		client_protocols,
		c_args: ['-Wno-unused-parameter'],
		dependencies: [wayland_client],
	)
	scenario_env.set('CANVAS_ICON_CLIENT', icon_client.full_path())
	# The remote session program and the stand-ins it is run against.
	scenario_env.set('CANVAS_REMOTE_SESSION', wayland_canvas_remote.full_path())
	scenario_env.set('CANVAS_STANDIN_PYTHON', standin_python.full_path())
	remote_standins = meson.project_source_root() / 'tests/scenarios/remote-standins'
	scenario_env.set('CANVAS_MAC_STANDIN', remote_standins / 'mac.py')
	scenario_env.set('CANVAS_SECRETS_STANDIN', remote_standins / 'secret_service.py')
	scenario_env.set('CANVAS_NOTIFICATIONS_STANDIN', remote_standins / 'notifications.py')
	scenario_env.set('CANVAS_SSH_STANDIN', remote_standins / 'bin/ssh')
	# The check connects to the Mac's own address, which no scenario can listen on: preloaded
	# into it, this library sends a connect to a documentation address to a stand-in's port.
	connect_redirect = shared_library(
		'canvas-connect-redirect',
		'tests/scenarios/remote-standins/connect_redirect.c',
		# preloaded into programs built without sanitizers, so it carries none
		override_options: ['b_sanitize=none'],
	)
	scenario_env.set('CANVAS_CONNECT_REDIRECT_SO', connect_redirect.full_path())
	if standins_py != ''
		scenario_env.set('CANVAS_BAR_STANDIN_PY', standins_py)
		scenario_env.set(
			'CANVAS_BAR_STANDINS',
			meson.project_source_root() / 'tests/scenarios/bar-standins.py',
		)
		# The agents panel's widget runs the collector by name; the bar
		# scenario points its PATH at the build tree's copy.
		scenario_env.set('WAYLAND_CANVAS_AGENT_USAGE', agent_usage.full_path())
	endif
	# The bar scenario is a file per phase under tests/scenarios/bar/.
	bar_parts = [
		'agent_helpers',
		'agents',
		'appbar',
		'appbar_hover',
		'barwrites',
		'bring_up',
		'bringup',
		'edge_helpers',
		'edges',
		'handover',
		'main',
		'media',
		'network',
		'nightlight',
		'note_helpers',
		'notes',
		'overview',
		'pixels',
		'plugin_settings',
		'plugins',
		'power',
		'recording',
		'remote_page',
		'screenshots',
		'settings',
		'settings_helpers',
		'settings_key',
		'settings_pages',
		'shared',
		'socket',
		'standins',
		'starts',
		'surfaces',
		'theme',
		'toolbar',
		'walk',
		'watcher',
		'wheel',
		'world',
	]
	foreach scenario : runnable
		scenario_sources = ['tests/scenarios/' + scenario + '.cpp']
		if scenario == 'bar'
			scenario_sources = []
			foreach part : bar_parts
				scenario_sources += 'tests/scenarios/bar/' + part + '.cpp'
			endforeach
		endif
		# The gestures scenario counts the allocations of its drag and pinch
		# frames. A sanitizer owns malloc, so its builds leave the counter
		# out and the scenario says so.
		if scenario == 'gestures' and get_option('b_sanitize') == 'none'
			scenario_sources += 'tests/scenarios/alloc-counter.c'
		endif
		exe = executable(
			'scenario-' + scenario,
			scenario_sources,
			protocol_headers,
			include_directories: [src_inc, harness_inc],
			link_with: ['remotescreen', 'remotewindows', 'remotepopups', 'remoteoffscreen', 'remoterestore', 'remotepagelive'].contains(scenario) ? [harness_lib, core_lib, remote_lib] : [harness_lib, core_lib],
			dependencies: core_deps,
		)
		# Scenarios run side by side: each has its own display, control
		# socket, scratch folder and buses.
		if scenario != 'bar'
			# The remote scenarios run the session program and preload the connect shim, which
			# the test names by path only, so they are built for the test.
			needs_built = remote_scenarios.contains(scenario) ? [wayland_canvas_remote, connect_redirect] : []
			# session waits for the wall clock's next minute (the lock's clock),
			# so it gets the bar phases' time on a loaded machine
			# remotepopups (the Mac's menus and tooltips as popups) and remoteoffscreen (its windows
			# that leave its screen) are variants of remotewindows
			test({'remotepopups': 'remotewindows-popups', 'remoteoffscreen': 'remotewindows-offscreen'}.get(scenario, scenario), exe, suite: 'scenarios',
				depends: needs_built, timeout: scenario == 'session' ? 300 : 180, env: scenario_env)
			# savedstate also runs the way a nested or headless compositor
			# does, which owns no session files
			if scenario == 'savedstate'
				test('savedstate-plain', exe, args: ['plain'], suite: 'scenarios',
					timeout: 180, env: scenario_env)
			endif
			# remotescreen is the screen as one window; its variant is the ways a session fails
			if scenario == 'remotescreen'
				test('remotescreen-failures', exe, args: ['failures'], suite: 'scenarios',
					depends: needs_built, timeout: 180, env: scenario_env)
			endif
			# remoterestore is a login that brings a remote session back; its variants are the
			# login with restore = off, which brings nothing back, and an account that shows the
			# Mac's windows one by one, each put back by its name
			if scenario == 'remoterestore'
				foreach variant : ['off', 'windows']
					test('remoterestore-' + variant, exe, args: [variant], suite: 'scenarios',
						depends: needs_built, timeout: 180, env: scenario_env)
				endforeach
			endif
			# remotepagelive is the Remote page over the real session program: a shell reload with
			# a session connected; its variant is the ways a session fails, said on the page
			if scenario == 'remotepagelive'
				test('remotepagelive-failures', exe, args: ['failures'], suite: 'scenarios',
					depends: needs_built, timeout: 180, env: scenario_env)
			endif
			# remotewindows is the Mac's windows one by one; its variants are a Retina Mac on an
			# output of scale 2, the ways the windows are out of reach, and what the user does to
			# a window: clicks, keys, scroll, closing, sizing, the clipboard and the cursor
			if scenario == 'remotewindows'
				foreach variant : ['scale2', 'fallbacks', 'input']
					test('remotewindows-' + variant, exe, args: [variant], suite: 'scenarios',
						depends: needs_built, timeout: 180, env: scenario_env)
				endforeach
			endif
			# restorecanvas runs with both screens, with one of them, and with
			# no session file
			if scenario == 'restorecanvas'
				foreach variant : ['one', 'none']
					test('restorecanvas-' + variant, exe, args: [variant], suite: 'scenarios',
						timeout: 180, env: scenario_env)
				endforeach
			endif
			# restorewindows runs with the session the last one ended with
			# (a session.json), with the saved one (restore = saved and a
			# saved-session.json), with restore = off, and with what the rest
			# of a restore places (a tiled desktop, a fullscreen window, an X11
			# window), with a fullscreen window whose first buffer comes
			# after the restore's wait has lapsed (about 70 s), and with a
			# restore whose timer cannot be made
			if scenario == 'restorewindows'
				foreach variant : ['saved', 'off', 'places', 'late', 'timer']
					test('restorewindows-' + variant, exe, args: [variant], suite: 'scenarios',
						timeout: 180, env: scenario_env)
				endforeach
			endif
			continue
		endif
		# Each bar phase is a test of its own after the bring-up every run
		# takes, so a change runs only the phases that cover it
		# (`meson test -C build --suite bar` runs them all); bar-phases fails
		# when the runner has a phase this list lacks.
		bar_phases = ['walk', 'plugins', 'overview', 'toolbar', 'theme', 'watcher',
			'nightlight', 'wheel', 'notes', 'network', 'agents', 'recording', 'edges',
			'barwrites', 'socket', 'settings', 'appbar', 'plugin_settings', 'settings_pages',
			'remote_page', 'appbar_hover', 'screenshots', 'shared', 'handover', 'media', 'settings_key', 'power']
		test('bar-phases', exe, args: ['--phases', ','.join(bar_phases)],
			suite: 'scenarios', env: scenario_env)
		foreach phase : bar_phases
			test('bar-' + phase, exe, args: [phase], suite: ['scenarios', 'bar'],
				timeout: 300, env: scenario_env)
		endforeach
	endforeach
endif

# The README's media: the tour stages the canvas at work with real apps on
# the headless backend, takes its stills and records its walkthrough;
# tools/media.py runs it. Built with everything, so it keeps compiling
# against the compositor it shows.
executable(
	'media-tour',
	'tools/media/tour.cpp',
	protocol_headers,
	include_directories: [src_inc, harness_inc],
	link_with: [harness_lib, core_lib],
	dependencies: core_deps,
)

# The default-session tool against fake roots, one per display manager.
test(
	'packaging',
	find_program('tests/test_packaging.sh'),
	suite: 'packaging',
	is_parallel: false,
	timeout: 120,
	env: test_env,
)

# The plan tools, the autopilot hook and agent-setup.sh against scratch copies.
test(
	'agent-tools',
	find_program('tests/test_agent_tools.sh'),
	suite: 'packaging',
	is_parallel: false,
	timeout: 120,
	env: test_env,
)

# A test that cannot run here is registered all the same, as one that exits
# 77 (meson's SKIP) and names what it lacks.
skip_test = find_program('tests/skip.sh')
foreach name, skip : skipped
	test(name, skip_test, args: [name, skip['lack']], suite: skip['suite'])
	summary(name, skip['lack'], section: 'Skipped tests')
endforeach
