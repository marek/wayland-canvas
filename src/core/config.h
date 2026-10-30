#pragma once

#include <cstddef>
#include <cstdint>

// Compile-time constants (dwl-style): edit and rebuild. Keybindings and the
// other user settings are canvas.conf's (core/settings.h).
namespace config {

// Server-side window decorations, logical pixels (Windows 11 metrics).
inline constexpr int titlebar_height = 32;
inline constexpr int button_width = 46;
inline constexpr int border_width = 1;
inline constexpr int resize_margin = 8; // invisible resize grab area outside the frame
// The smallest content size an interactive resize leaves a window, canvas pixels; a
// client's own minimum size, when larger, wins.
inline constexpr int resize_min_width = 100;
inline constexpr int resize_min_height = 60;
inline constexpr const char *title_font = "Sans 10";
inline constexpr int title_padding = 12;
inline constexpr const char *ui_font = "Sans 10";
inline constexpr const char *ui_font_bold = "Sans Bold 10";
// Logical px around the text of a banner on a panel: the hint, the help line,
// the picker's size label.
inline constexpr int panel_text_pad_x = 10;
inline constexpr int panel_text_pad_y = 5;
// The text textures of the compositor's own UI kept between frames, one per
// distinct text, colours and scale; the least recently used go past this.
inline constexpr std::size_t text_cache_entries = 512;

// The compositor's palette, 0xRRGGBBAA: one entry per thing it draws. The
// active one is Theme::colors() (core/theme.h); the compositor starts dark.
struct Palette {
	uint32_t canvas;
	uint32_t grid;
	uint32_t title_active, title_inactive;
	uint32_t text_active, text_inactive;
	uint32_t button_hover, button_press;
	uint32_t close_hover, close_press, close_text;
	uint32_t border_active, border_inactive;
	uint32_t frame, frame_hover; // desktop outlines; hover: the one under the pointer
	uint32_t accent, accent_text; // overview target; text on an accent fill
	uint32_t combine, abandon;
	uint32_t dim; // over wallpapers while zoomed out
	uint32_t panel, panel_text; // overview labels, hints, shelf
	uint32_t picker_cross; // the picker's crosshair lines
	uint32_t launcher, launcher_border, launcher_search, launcher_selected,
		launcher_hover, launcher_text, launcher_dim_text, launcher_backdrop;
};

inline constexpr Palette palette_dark{
	.canvas = 0x14161bff,
	.grid = 0xffffff0c,
	.title_active = 0x202020ff,
	.title_inactive = 0x2b2b2bff,
	.text_active = 0xffffffff,
	.text_inactive = 0x8c8c8cff,
	.button_hover = 0xffffff1a,
	.button_press = 0xffffff0f,
	.close_hover = 0xc42b1cff,
	.close_press = 0xa52618ff,
	.close_text = 0xffffffff,
	.border_active = 0x0078d4ff,
	.border_inactive = 0x3c3c3cff,
	.frame = 0xc8ccd4d0, // virtual desktop dashed outline
	.frame_hover = 0xffffffff,
	.accent = 0x4c9bffff,
	.accent_text = 0x14161bff, // near-black on the mid-blue (6:1; white manages 2.8)
	.combine = 0x3ddc84ff,
	.abandon = 0xff6b5bff,
	.dim = 0x000000a0,
	.panel = 0x101216e0,
	.panel_text = 0xe8eaedff,
	.picker_cross = 0xffffffcc,
	.launcher = 0x1f1f1ff5,
	.launcher_border = 0x3a3a3aff,
	.launcher_search = 0x2b2b2bff,
	.launcher_selected = 0x0078d4ff,
	.launcher_hover = 0xffffff14,
	.launcher_text = 0xffffffff,
	.launcher_dim_text = 0x9a9a9aff,
	.launcher_backdrop = 0x00000060,
};

// The light palette, anchored on the bar's ([shell/theme.md]): background
// #e1e2e7, text #3760bf, attention #f52a65.
inline constexpr Palette palette_light{
	.canvas = 0xe1e2e7ff,
	.grid = 0x00000012,
	.title_active = 0xf2f3f7ff,
	.title_inactive = 0xe4e5eaff,
	.text_active = 0x1f2430ff,
	.text_inactive = 0x767a86ff,
	.button_hover = 0x0000001a,
	.button_press = 0x0000000f,
	.close_hover = 0xf52a65ff,
	.close_press = 0xd52251ff,
	.close_text = 0xffffffff,
	.border_active = 0x3760bfff,
	.border_inactive = 0xb0b3bcff,
	.frame = 0x5a6072d0,
	.frame_hover = 0x1f2430ff,
	.accent = 0x3760bfff,
	.accent_text = 0xffffffff, // white on the dark blue, as the light launcher rows
	.combine = 0x1a9e68ff,
	.abandon = 0xe5484dff,
	.dim = 0x000000a0, // dims wallpapers in the overview in both modes
	.panel = 0xf4f5f8f0,
	.panel_text = 0x1f2430ff,
	.picker_cross = 0x1f2430cc,
	.launcher = 0xf4f5f8f5,
	.launcher_border = 0xd1d4dcff,
	.launcher_search = 0xe6e8ecff,
	.launcher_selected = 0x3760bfff,
	.launcher_hover = 0x00000014,
	.launcher_text = 0x1f2430ff,
	.launcher_dim_text = 0x767a86ff,
	.launcher_backdrop = 0x00000060,
};

// Panning.
inline constexpr double scroll_pan_speed = 1.5; // 2-finger scroll over empty canvas

// Hops: a swipe, in the normal view and the overview alike. The finger counts
// of the gestures below are the default `swipes` preset; four-finger-hops swaps
// 3 and 4 (docs/intents/input/gestures.md). Touchpad units are libinput's
// (roughly pointer pixels).
inline constexpr double hop_threshold = 36.0; // 3-finger travel that triggers a jump to the next desktop
inline constexpr double hop_cone_deg = 60.0; // how far off the swipe direction a desktop may lie

// Releasing a zoom swipe reads how fast the fingers were moving.
inline constexpr double swipe_velocity_weight = 0.2; // share of the newest event in a swipe's smoothed speed: one jittery event does not decide a flick
inline constexpr double swipe_flick_velocity = 0.5; // touchpad units per ms past which a released zoom swipe completes whatever its travel

// Per-desktop scale (Super + 2-finger pinch): a desktop's frame is its
// base size divided by its scale, and its windows are shown at it.
inline constexpr double desktop_scale_min = 0.25;
inline constexpr double desktop_scale_max = 2.0;
// Released pinches settle on this step of scale; 100 % is one of the steps,
// so a near-100 pinch catches it exactly.
inline constexpr double desktop_scale_step = 0.05;
// A zoom key (Super+Plus, Super+Minus) moves the scale of the desktop shown by
// this much: a whole number of the steps above, so it lands on the pinch's.
inline constexpr double desktop_scale_key_step = 0.10;
// Super+Ctrl with a scroll: this much scrolled distance (a wheel notch is 15)
// is one zoom key's step.
inline constexpr double scroll_scale_travel = 15.0;

// Overview (zoomed-out view).
inline constexpr double overview_swipe_distance = 260.0; // 4-finger travel for a full zoom transition
inline constexpr double overview_commit = 0.25; // progress past which a released zoom gesture completes
inline constexpr double overview_swipe_zoom_travel = 400.0; // 4-finger travel that scales the overview zoom by a factor of e
inline constexpr double overview_scroll_zoom_travel = 200.0; // Ctrl + scroll distance that scales the overview zoom by a factor of e
inline constexpr double overview_max_zoom = 0.30; // relative to a view at 100 %; further out below it
inline constexpr double overview_min_zoom = 0.02;
inline constexpr double overview_zoom_limit = 0.75; // the closest a pinch or the wheel zooms the overview in
inline constexpr int overview_margin = 80; // logical px kept around the content

// The overview's desktop tabs, logical px: a tab sits above its desktop's frame,
// and holds the label, the Tile switch and the Abandon button in a row.
inline constexpr int tab_height = 28; // the row of label and buttons
inline constexpr int tab_lift = 4; // the gap between a tab and its frame
inline constexpr int tab_pad = 12; // before the label
inline constexpr int tab_gap = 8; // between the label and the buttons
inline constexpr int tab_button = 24; // the buttons are squares this wide
inline constexpr int tab_button_gap = 6; // between the two buttons
inline constexpr int tab_button_inset = 2; // from the tab's top to its buttons
inline constexpr int tab_label_guess = 9; // px a character before the label is drawn once

// The overview's bottom stack, logical px, from the bottom edge up: the help
// line, the row a hint takes, the shelf.
inline constexpr int overview_help_margin = 12; // kept clear around the help line: below it, and at each side
inline constexpr int overview_hint_gap = 8; // between the help line and the hint's row
inline constexpr int overview_shelf_gap = 16; // between the hint's row and the shelf
inline constexpr int overview_help_guess_h = 28; // before the help line is drawn once
inline constexpr int shelf_thumb_w = 160; // a shelf thumbnail's width
inline constexpr int shelf_thumb_h = 100; // and its height
inline constexpr int shelf_gap = 12; // between thumbnails
inline constexpr int shelf_backing = 10; // the panel behind the shelf, beyond its thumbnails
inline constexpr int shelf_title_strip = 16; // under a thumbnail, for the title
inline constexpr int hint_ms = 2000; // how long a hint stays unless it asks for longer
inline constexpr int hint_bottom_margin = 48; // the hint's gap above the bottom edge outside the overview

inline constexpr double abandon_distance = 200.0; // 4-finger sideways travel that abandons a desktop
inline constexpr double pinch_tile_scale = 1.30; // 3-finger spread past this tiles
inline constexpr double pinch_combine_scale = 0.72; // 3-finger pinch below this combines
inline constexpr double combine_overlap = 0.5; // dropping a frame this far onto another combines them

inline constexpr double anim_ms = 280.0;
inline constexpr int tile_gap = 8;
inline constexpr int desktop_gap = 8; // canvas px between desktops made beside desktop 1
inline constexpr int cascade_step = 32; // canvas px a window opening on a taken spot moves by
inline constexpr double drag_threshold = 6.0; // px before a press becomes a drag
// A finger held this long within drag_threshold on the compositor's UI is a
// right click (docs/intents/input/touch-and-pen.md).
inline constexpr int touch_hold_ms = 600;
// Two fingers on the canvas pinch once their distance changes by this
// fraction before their middle has travelled drag_threshold; else they look away.
inline constexpr double touch_pinch_ratio = 0.08;
inline constexpr uint32_t double_click_ms = 400;
// Two lone Super taps this close are the double tap; a single tap with an
// action of its own waits this long while an action holds the double tap.
inline constexpr uint32_t double_tap_ms = 300;

// Input devices: the keyboard, the key repeat and the pointers are
// canvas.conf's [input]; the cursor is not.
inline constexpr int cursor_size = 24;

// Commands run through /bin/sh -c.
inline constexpr const char *terminal_cmd = "exec ${TERMINAL:-foot}";
// A window opens in the overview target it was launched for while its
// launch is this recent: a cold start of a large app fits, and it matches
// how long wlroots keeps an xdg-activation token.
inline constexpr double launch_trace_ms = 30000.0;

// The apps a restore at login starts all at once, and each opens its windows
// within this time of its launch: a cold start of a heavy app on a busy login
// outlasts launch_trace_ms.
inline constexpr double restore_launch_trace_ms = 60000.0;

// The desktop name every client sees, XDG_CURRENT_DESKTOP; "wlroots" lets the
// portal pick its wlroots backend where our portals config is not installed.
// An autostart entry's OnlyShowIn and NotShowIn are read against it.
inline constexpr const char *desktop_names = "wayland-canvas:wlroots";
// A desktop entry larger than this is read as an empty one.
inline constexpr std::size_t desktop_entry_max_bytes = 256 * 1024;

// X11 windows through Xwayland (docs/intents/windows/x11.md). Zoomed out,
// X's pointer is moved back to the middle of X's screen before it comes
// this close to an edge, in X pixels.
inline constexpr int x11_pointer_margin = 128;
// A press, scroll, touch or pen tip for an X11 window waits until X has taken
// in the window moves sent before it, at most this long, in ms.
inline constexpr int x11_input_wait_ms = 50;

// App launcher: tap the logo key (or Super+Space).
inline constexpr int launcher_width = 600;
inline constexpr int launcher_search_height = 56;
inline constexpr int launcher_row_height = 44;
inline constexpr int launcher_max_rows = 10;
inline constexpr int launcher_icon = 28;
inline constexpr const char *launcher_font = "Sans 11";
inline constexpr const char *launcher_search_font = "Sans 13";
inline constexpr int launcher_pad = 12; // around the search field and the rows
inline constexpr int launcher_gap = 8; // between the search field, the rows and the footer
inline constexpr int launcher_footer_height = 28; // the line under the rows
inline constexpr int launcher_margin_x = 16; // kept clear on each side of the panel
inline constexpr int launcher_margin_y = 32; // and above and below it

// Window switcher: Alt+Tab. The chord's modifiers held less than this long
// go to the previous window without the panel showing.
inline constexpr int switcher_delay_ms = 150;
inline constexpr int switcher_tile_w = 220;
inline constexpr int switcher_tile_h = 170;
inline constexpr int switcher_header_h = 32; // a tile's icon and title row
inline constexpr int switcher_icon = 20;
inline constexpr int switcher_gap = 12; // between tiles
inline constexpr int switcher_pad = 20; // around the tiles
inline constexpr int switcher_margin = 32; // kept clear on each side of the panel

// A window's own icon (xdg-toplevel-icon-v1, docs/intents/platform/protocols.md).
// The app bar draws it at `app_bar_icon` logical px (plugins/canvas.apps/AppEntry.qml).
// The sizes advertised to clients, in px: what the switcher and the app bar draw,
// each at one and at two times an output's scale. A buffer over
// `toplevel_icon_max_px` is left out, and an icon keeps at most
// `toplevel_icon_max_buffers`. The PNG of a buffer icon is written to
// <icon_files_dir>/<wayland display>/ in $XDG_RUNTIME_DIR.
inline constexpr int app_bar_icon = 24;
inline constexpr int toplevel_icon_sizes[] = {switcher_icon, app_bar_icon,
	2 * switcher_icon, 2 * app_bar_icon};
inline constexpr int toplevel_icon_max_px = 512;
inline constexpr std::size_t toplevel_icon_max_buffers = 16;
inline constexpr const char *icon_files_dir = "wayland-canvas/icons";

// Top bar: a Quickshell client autostarted by Server::start() when qs is on
// PATH. Its config is found beside the compositor binary at one of the two
// relative paths below (build tree, install prefix), or at
// $WAYLAND_CANVAS_SHELL_DIR when set. -B starts the compositor without it.
inline constexpr const char *bar_program = "qs";
inline constexpr const char *bar_shell_build_dir = "../shell";
inline constexpr const char *bar_shell_install_dir = "../share/wayland-canvas/shell";

// Control socket for shell clients and `wayland-canvas msg`: <prefix>-<wayland
// display>.sock in $XDG_RUNTIME_DIR, exported to spawned clients as
// $WAYLAND_CANVAS_SOCKET. A line over `ipc_max_line` bytes, or a subscriber
// with over `ipc_max_queued` unread bytes, is answered then dropped: a client
// can never stall the compositor.
inline constexpr const char *ipc_socket_prefix = "wayland-canvas";
inline constexpr std::size_t ipc_max_line = 64 * 1024;
inline constexpr std::size_t ipc_max_queued = 1024 * 1024;

// Shots, recordings and the capture UI. The recorder is an optional
// dependency: without it on PATH, recordings fail with a hint and shots
// keep working.
inline constexpr int capture_thumbnail_max_w = 240; // logical px
inline constexpr int capture_thumbnail_max_h = 140;
inline constexpr int capture_thumbnail_margin = 12; // from the output's corner
inline constexpr int capture_thumbnail_ms = 5000; // shown before it fades
inline constexpr int capture_toolbar_button_w = 84; // logical px
inline constexpr int capture_toolbar_button_h = 56;
inline constexpr int capture_toolbar_gap = 8; // between buttons and rows
inline constexpr int capture_toolbar_group_gap = 20; // shots | recordings
inline constexpr int capture_toolbar_pad = 12; // panel padding
inline constexpr int capture_toolbar_options_h = 36; // the options row
inline constexpr int capture_toolbar_footer_h = 24; // the "Esc closes" line
inline constexpr int capture_toolbar_margin = 24; // from the output's bottom
inline constexpr double capture_pick_outline = 2.0; // the selection's outline
inline constexpr int capture_pick_label_gap = 8; // the size label from it
inline constexpr int capture_countdown_ms = 1000; // one tick of the countdown
inline constexpr int capture_timer_steps[] = {0, 5, 10}; // none, 5 s, 10 s
inline constexpr const char *capture_recorder = "ffmpeg"; // encodes the frames
inline constexpr int capture_recorder_fps = 60; // frames piped per second
inline constexpr int capture_recorder_poll_ms = 200; // the reaper's poll
inline constexpr int capture_recorder_stop_ms = 2000; // teardown wait

// A plugin's surface on the plane names itself with this prefix, so the
// compositor knows it belongs on the canvas before it is told where
// (docs/intents/platform/ipc.md).
inline constexpr const char *canvas_surface_prefix = "wayland-canvas-canvas-";

// The lock screen (ext-session-lock-v1). The fill is what an output shows
// while no locker surface covers it: locked with nothing drawn yet, or a
// locker that died.
inline constexpr uint32_t lock_fill = 0x000000ff;
// How long a sleep is held back for the lock to be drawn; past it the
// machine sleeps anyway, locked or not.
inline constexpr int lock_sleep_wait_ms = 5000;
// How long after the last input the screens go off while the session is
// locked, whatever minutes screen-off-idle names (docs/intents/platform/outputs.md).
inline constexpr int screen_off_locked_ms = 60 * 1000;
// The quit chord asks first (core/quit.h): how long its hint stays, which is
// how long a second press counts as the answer, and how long the windows have
// to close once they are asked to before the ones left open are counted.
inline constexpr int quit_confirm_ms = 3000;
inline constexpr int quit_close_wait_ms = 5000;
// Restore at login (docs/intents/workspace/restore-at-login.md): the files
// live in $XDG_STATE_HOME/<session_state_dir>, and the state the session
// ends with is kept current by a write at most once in
// session_keep_interval_ms after a change. A file that cannot be read is set
// aside under its own name with the suffix.
inline constexpr const char *session_state_dir = "wayland-canvas";
inline constexpr const char *session_file = "session.json";
inline constexpr const char *saved_session_file = "saved-session.json";
inline constexpr const char *set_aside_suffix = ".bad";
// A session file larger than this is not read: it is set aside.
inline constexpr std::size_t session_file_max_bytes = 16 * 1024 * 1024;
inline constexpr int session_keep_interval_ms = 5000;
// How long after the start of a login a restore keeps the places of windows
// that have not come back; the ones still unclaimed are then dropped. As long
// as its launches are traced (restore_launch_trace_ms), so the last app
// launched still finds its windows' places.
inline constexpr int restore_wait_ms = static_cast<int>(restore_launch_trace_ms);
// The protocol's sessions (xdg-session-management-v1) in app_sessions_file:
// at most app_sessions_max are kept across logins, the least recently used
// dropped first, and each holds at most app_session_toplevels_max window
// names, the least recently set dropped first. A session id or a window name
// is at most app_session_text_max_bytes of UTF-8.
inline constexpr const char *app_sessions_file = "app-sessions.json";
inline constexpr std::size_t app_sessions_max = 64;
inline constexpr std::size_t app_session_toplevels_max = 32;
inline constexpr std::size_t app_session_text_max_bytes = 512;
} // namespace config
