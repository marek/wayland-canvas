# Protocols and limitations

What wayland-canvas speaks to clients and tools, and what it does not do.

## Protocols

xdg-shell, xdg-decoration and KDE server-decoration (server-side by default;
clients that negotiate neither keep their own decorations), layer-shell (bars,
launchers, wallpapers, notifications), foreign-toplevel management (taskbars can
restore minimized windows), xdg-activation, pointer-gestures, relative-pointer,
pointer-constraints (a game or a virtual machine locks or confines the pointer
while it has the keyboard),
cursor-shape, screencopy/export-dmabuf (grim, and screen sharing through
xdg-desktop-portal-wlr), ext-session-lock (the screen lock; swaylock and
hyprlock work too), wlr-gamma-control (wlsunset, gammastep), wlr-output-power-management (wlopm, swayidle's
dpms commands), wlr-output-management (wlr-randr, kanshi, wdisplays), data-control,
primary selection,
viewporter, fractional-scale, presentation-time, single-pixel-buffer, idle-notify,
idle-inhibit, virtual-keyboard, keyboard-shortcuts-inhibit (a virtual machine
or a remote desktop keeps every shortcut while it has the keyboard; Super+Escape
takes them back from a window that holds them), text-input and input-method
(fcitx5 and ibus type into the focused window, and their candidate list opens
beside the text cursor, on a zoomed canvas as well), xdg-output, linux-dmabuf and
security-context.

## Sandboxed apps

An app that a sandbox such as Flatpak connects through a security context is
offered no screen capture, clipboard managers, virtual keyboards, input
methods, shortcut inhibition, window lists, gamma control, layer surfaces,
session lock or screen power control: grim, screen-sharing tools and the like
see only the app's own window, and an app that binds one anyway is
disconnected. Everything an ordinary app needs — windows, the clipboard,
drag and drop, the pointer lock, text input — stays. Screen sharing from a
sandboxed browser goes through the portal, which is not sandboxed.

## Limitations

X11 windows are drawn at scale 1 on a hi-dpi output (right-sized, a little
soft); no output-configuration protocol (set the scale with `-S`), the night
light needs an output with a gamma ramp of its own (a nested or headless run
shows none), full repaint of an output per changed frame (no damage regions),
no window open/close animations.

## See also

[The session](session.md) for what runs beside the protocols, and
[Install, build and run](install.md) for the `-S` option.
