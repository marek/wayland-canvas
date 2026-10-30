# Protocols

> Owns which Wayland protocols are supported and the policy each is
> held to.

## Requirement

Clients integrate through standard protocols. Every protocol enabled
carries a policy — what it enables and what binds it; a protocol
without a policy is not added.

| Protocol | Enables / policy |
|---|---|
| xdg-shell | application windows ([../windows/window-management.md](../windows/window-management.md)) |
| xdg-dialog-v1 | a wayland dialog says it is modal: it floats over the window it blocks, even on a tiled desktop ([../windows/window-management.md](../windows/window-management.md)) |
| Xwayland | X11 applications: the window manager is the compositor, and an X11 window is a view ([../windows/x11.md](../windows/x11.md)); the X server starts with the first X11 client |
| xdg-decoration | negotiating server-side decorations; server-side is what the compositor offers ([../windows/title-bars.md](../windows/title-bars.md)) |
| server-decoration (KDE) | server-side decorations for clients that speak the KDE protocol instead |
| layer-shell | bars, launchers, wallpapers, notifications; the top layer hides under a fullscreen window; within a layer the newest surface is on top, for drawing and for input alike; exclusive zones carve the usable area ([outputs.md](outputs.md)) |
| foreign-toplevel-management | taskbars and docks: each window's title, app id and state; activate, maximize, minimize, fullscreen and close requests are honoured ([../windows/window-management.md](../windows/window-management.md)) |
| xdg-activation | activation only with tokens that came from real input |
| pointer-gestures | the gestures the canvas does not claim are forwarded to clients ([../input/gestures.md](../input/gestures.md)) |
| relative-pointer | relative pointer motion for clients that ask for it, in the client's own px at the zoom its window is drawn at; a locked pointer still delivers it ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)) |
| pointer-constraints-v1 | a client's lock or confinement of the pointer to its surface, active while the surface has the pointer focus and its window the keyboard; the confine region follows the window on a zoomed canvas, a lock's position hint is honoured on release, and compositor grabs keep working ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)) |
| wl_seat touch | touchscreens: a touch on a client surface reaches its client as touch ([../input/touch-and-pen.md](../input/touch-and-pen.md)) |
| tablet-v2 | the pen: in and out of range, motion, pressure, tilt, the tip and the buttons, for the client under it ([../input/touch-and-pen.md](../input/touch-and-pen.md)) |
| cursor-shape | standard cursor shapes |
| screencopy, export-dmabuf | screenshots and capture (grim), and screen sharing through the portal ([below](#screen-sharing)); a copy asks for a frame through `needs_frame` ([../render/rendering.md](../render/rendering.md), [../bugs/screencopy-never-returned.md](../bugs/screencopy-never-returned.md)) |
| ext-image-copy-capture-v1 | offscreen capture (grim, the portal's sharing): an output or one window ([../render/rendering.md](../render/rendering.md)); a window source re-renders the window alone at its told scale, and a frame request is always answered — with a fresh render, never damage-gated |
| ext-foreign-toplevel-list-v1 | one handle per mapped window, its title and app id kept current; the identifier names a window for capture (grim -T) |
| data-control, primary-selection | clipboard and primary selection |
| viewporter, fractional-scale | client-side scaling to the output scale ([../render/hidpi.md](../render/hidpi.md)) |
| presentation-time | per-frame presentation feedback ([../render/rendering.md](../render/rendering.md)) |
| single-pixel-buffer | solid-colour buffers |
| idle-notify, idle-inhibit | idle notification and inhibition; an inhibitor also stands down the idle lock ([../shell/lock.md](../shell/lock.md)) |
| wlr-output-power-management-v1 | a client (wlopm, swayidle's dpms commands) turns an output off and on; its off is a reason of its own beside the idle policy and the lid ([outputs.md](outputs.md)) |
| wlr-output-management-v1 | a client (wlr-randr, kanshi, wdisplays) reads the outputs' mode, scale, transform, position and power and sets them at run time ([outputs.md](outputs.md)) |
| wlr-gamma-control-v1 | a client's gamma table per output (wlsunset, gammastep); while it holds one, the built-in night light steps aside there ([../render/night-light.md](../render/night-light.md)) |
| ext-session-lock-v1 | locking the session: one locker at a time, the lock outliving its client ([../shell/lock.md](../shell/lock.md)) |
| virtual-keyboard | virtual keyboards; the scenarios type with wtype |
| keyboard-shortcuts-inhibit-v1 | a window that asks keeps every key while it has the keyboard; the one chord the compositor still takes is VT switching ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)) |
| text-input-v3 | a text field's wish for text input, with the text around the cursor, the content type and where the text cursor is; it follows the keyboard focus and is entered only while an input method runs ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md#text-input-and-the-input-method)) |
| input-method-v2 | the seat's one input method (fcitx5, ibus): activated by the focused text input, it holds the keyboard through a grab while active, commits and pre-edits text back, and has a popup drawn beside the text cursor; it takes its keys after the bindings and hands back what it did not use through a virtual keyboard ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md#text-input-and-the-input-method)) |
| security-context-v1 | a sandbox engine (flatpak) hands the compositor a socket, and every client that connects through it is sandboxed: it is offered none of the privileged globals ([Globals](#globals)) |
| xdg-session-management-v1 | an app names each of its windows in a session and asks for them back at its next launch; the compositor keeps each name's window state (box, mode, minimized, its slice and desktop by number) current while the app runs and across logins, up to a bound, and puts the window back by that state ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)). Two clients asking for one session: the newer takes it and the older one is told it was replaced |
| xdg-toplevel-icon-v1 | a window's own icon, given as a theme name or as square buffers of several sizes and scales, applied at the toplevel's next commit, gone with an unset or an empty icon and when the window unmaps. The compositor advertises the sizes it draws the icon at, the switcher's and the app bar's each at one and at two times an output's scale (`config::toplevel_icon_sizes`, derived from the sizes those two draw), so a client with a buffer of one of them is drawn without scaling; it keeps a copy of the buffers it can read (ARGB8888 or XRGB8888, at most `config::toplevel_icon_max_px` on a side, a larger one is left out, at most `config::toplevel_icon_max_buffers` of them), so nothing of the client's stays held. A name is only ever a theme icon name: one with a `/` or a `..` is a path, which the compositor never opens and the window list never carries, so a window that names one has the icon of its buffers, else none. The window switcher draws it, and the window list hands it to the app bar ([../windows/switcher.md](../windows/switcher.md), [../shell/app-bar.md](../shell/app-bar.md), [ipc.md](ipc.md)) |

## Globals

Every global the compositor creates is in this table with its policy, and a
scenario holds the table to what a client is offered. A client that connected
through a security context (security-context-v1) is offered the globals that
are not marked hidden; it is the global filter that decides, for every client
and for every global, those created after the first client as well. The
privileged ones are named by interface, so a protocol added later is hidden
by adding its interface to the list, and a protocol that is not in this table
is not added.

| Global | Policy | Sandboxed client |
|---|---|---|
| `wl_compositor`, `wl_subcompositor` | surfaces and sub-surfaces; a sub-surface is drawn with its window, in the window's own place and zoom | offered |
| `wl_shm`, `zwp_linux_dmabuf_v1` | shared-memory and dmabuf buffers, created together by the renderer ([../render/rendering.md](../render/rendering.md)); dmabuf only where the renderer can import it | offered |
| `wl_output` | each screen: its place in the layout, size, scale and name ([outputs.md](outputs.md)) | offered |
| `zxdg_output_manager_v1` | the logical position, size and name of each output, the data `wl_output` carries, for toolkits that lay windows out by it | offered |
| `wl_seat` | keyboard, pointer, touch and the pen's tablet for the client with the focus | offered |
| `wl_data_device_manager`, `zwp_primary_selection_device_manager_v1` | the clipboard, drag and drop and the primary selection, for the client with the keyboard focus | offered |
| `xdg_wm_base`, `xdg_wm_dialog_v1`, `xdg_activation_v1` | xdg-shell, dialogs and activation (rows above) | offered |
| `zxdg_decoration_manager_v1`, `org_kde_kwin_server_decoration_manager` | server-side decorations (rows above) | offered |
| `wp_viewporter`, `wp_fractional_scale_manager_v1`, `wp_presentation`, `wp_single_pixel_buffer_manager_v1`, `wp_cursor_shape_manager_v1` | scaling, presentation feedback, solid buffers and cursor shapes (rows above) | offered |
| `zwp_pointer_gestures_v1`, `zwp_relative_pointer_manager_v1`, `zwp_pointer_constraints_v1`, `zwp_tablet_manager_v2` | the pointer's and the pen's extras (rows above); a constraint holds only while the client's surface has the pointer | offered |
| `zwp_text_input_manager_v3` | a text field's wish for text input (row above); it reaches an input method only when one runs | offered |
| `zwp_idle_inhibit_manager_v1`, `ext_idle_notifier_v1` | idle inhibition and notification (row above) | offered |
| `xdg_session_manager_v1` | windows named in a session and asked back by name (row above): a session holds nothing but the app's own window geometry, and its id cannot be guessed | offered |
| `xdg_toplevel_icon_manager_v1` | a window's own icon (row above): a client sets the icon of its own windows and reads nothing back; the compositor draws it small and names it in the window list, as it does the title and the app id, and no other Wayland client is told | offered |
| `zwlr_screencopy_manager_v1`, `zwlr_export_dmabuf_manager_v1` | reading the screen | hidden |
| `ext_image_copy_capture_manager_v1`, `ext_output_image_capture_source_manager_v1`, `ext_foreign_toplevel_image_capture_source_manager_v1` | reading an output or a window | hidden |
| `zwlr_data_control_manager_v1`, `ext_data_control_manager_v1` | reading and setting the clipboard from outside the focus | hidden |
| `zwp_virtual_keyboard_manager_v1` | typing for the user | hidden |
| `zwp_input_method_manager_v2` | being the seat's input method: it sees every key typed into a text field | hidden |
| `zwp_keyboard_shortcuts_inhibit_manager_v1` | keeping the compositor's shortcuts from the user | hidden |
| `zwlr_foreign_toplevel_manager_v1`, `ext_foreign_toplevel_list_v1` | listing and driving other clients' windows | hidden |
| `zwlr_gamma_control_manager_v1` | the screens' colour | hidden |
| `zwlr_layer_shell_v1` | surfaces above and below every window | hidden |
| `ext_session_lock_manager_v1` | locking the session | hidden |
| `zwlr_output_power_manager_v1`, `zwlr_output_manager_v1` | switching screens off, configuring them | hidden |
| `wp_security_context_manager_v1` | making a context for another socket: only the sandbox engine, an unsandboxed client, does | hidden |
| `xwayland_shell_v1` | the X server's shell, offered to the Xwayland client alone, never to another client | the X server only |

The list is sway's, with `zxdg_output_manager_v1` kept open (sway hides it): a
sandbox is offered `wl_output` with the same position, size and name, and the
toolkits that lay windows out by the xdg-output data keep working. Sway's
virtual-pointer, DRM-lease, transient-seat and workspace globals do not exist
here.

## Screen sharing

Apps share a screen — a Chrome presentation, a video call — through
xdg-desktop-portal's ScreenCast over PipeWire, and the portal's wlroots
backend (xdg-desktop-portal-wlr) captures through the ext-image-copy-capture
protocols: monitors from the outputs' committed frames, windows from the
compositor's own window sources ([above](#requirement)).

| Subject | Rule |
|---|---|
| Desktop name | every client sees `XDG_CURRENT_DESKTOP=wayland-canvas:wlroots`; the session file names the same two ([../workspace/packaging.md](../workspace/packaging.md)) |
| Backends | `wayland-canvas-portals.conf`, installed beside the portal's own configs, sends ScreenCast and Screenshot to the wlroots backend and the rest to the GTK one; where it is not installed (a run from the build tree) the portal finds the wlroots backend by the `wlroots` desktop name |
| Activation environment | the services the session bus starts (the portal and its backends) learn this compositor's `WAYLAND_DISPLAY` and desktop name at start, when the bus is this run's: a login session hands them over through systemd and restarts the portals an earlier session left running; a run on a bus of its own (`dbus-run-session`) hands them over on that bus; a run on the user's systemd bus that is not a login (nested, headless) leaves them to the host |
| Hand-back | on exit a login puts back the two values it replaced in the user's systemd environment (unsetting the ones that were unset) and restarts the portals, so they serve the session they were taken from — another compositor running on another VT shares its screens again. Unless another session has taken them since: then they are left to it. A crash hands nothing back |
| Sharing chooser | the xdpw config shipped as the file `sysconfdir/xdg/xdg-desktop-portal-wlr/wayland-canvas` — xdpw reads the file named after each element of `$XDG_CURRENT_DESKTOP` before its own `config` — runs the compositor's own picker as the chooser: `chooser_type = dmenu`, `chooser_cmd = wayland-canvas msg capture.pick`, reaching the compositor through the `$WAYLAND_DISPLAY` the session hands over ([ipc.md](ipc.md)); per-desktop, so another compositor's xdpw on the same bus never reads it. A run from the build tree needs the file in `~/.config/xdg-desktop-portal-wlr/` with the build's binary in `chooser_cmd` ([the guide](../../guide/capture.md#screen-sharing)) |
| Proof | the sharing scenario drives a private `dbus-run-session` portal — scratch XDG dirs, its own PipeWire, never the user's bus or portal — with the shipped chooser config byte for byte under its installed name and a session environment like the bus's own services have (no `$WAYLAND_CANVAS_SOCKET`, `wayland-canvas` found on `PATH`); its ScreenCast client must receive a PipeWire stream for a monitor and for a window. A machine without the portal pieces skips the phase |

The portal is one service per bus: while another session owns the user's
bus — a host compositor of a nested run, or a login on another VT — it shares
that session's screens, and a nested run is shared as the host's window.
Under `dbus-run-session` a run has a portal of its own, as a test only: the
apps in it lose the session's keyring (saved passwords and logins) and every
other service of the user's bus.

## Cross-links

- [wlroots.md](wlroots.md), [outputs.md](outputs.md),
  [../render/rendering.md](../render/rendering.md),
  [../workspace/build-and-run.md](../workspace/build-and-run.md).
