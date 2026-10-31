# Everyday flows and the review's fixes

Date: 2026-10-24 12:22 EDT

## Context

A whole-tree review found flows every desktop session has that wayland-canvas
lacks, and a handful of bugs. When this plan is done:

- VT switching works while the session is locked, on the keymaps that give
  Ctrl+Alt+Fn a symbol of its own.
- The keyboard layout, key repeat, tap-to-click, the click method, pointer
  speed and acceleration and left-handed buttons are set in `canvas.conf` and
  on an Input page of the settings window; shortcuts keep working while a
  non-Latin layout is active.
- Alt+Tab switches windows in the order they were used, keys move the focus
  to the neighbouring window, and the focus after a close stays on the screen
  the window was on.
- A window moves to a numbered desktop or to another screen; a maximized one
  keeps fitting and restores where it was.
- Volume, mute, brightness and media keys work and show the new level on
  screen; any plugin action can be bound to a chord; Super+I opens the
  settings window.
- Screens turn off when idle and when the lid closes over another screen;
  every screen starts on a desktop of its own.
- Quitting asks first and gives every window the chance to close; the power
  panel asks before it restarts, powers off or logs out.
- Input methods, pointer constraints, keyboard-shortcut inhibition and
  sandboxed clients are supported.
- Every control the guide lists is driven by a scenario.

Requirements:

- Every behaviour change updates the intent that owns it, the guide page that
  shows it and a test that covers it.
- A new setting defaults to today's behaviour. A new default shortcut includes
  Super, except Alt+Tab (Windows' own chord, as Alt+F4 is) and keys that type
  nothing (the media keys).
- The lock keeps every key but VT switching from the session.

Settled:

- The window switcher is the compositor's own UI, as the launcher is;
  Alt+Shift+Tab goes backwards. No gesture drives it: the normal view's
  four-finger sideways swipe stays free.
- focus-left … focus-down have no default keys; the user binds them.
- move-to-desktop-1 … 9 sit on Super+Alt+1…9 and follow the window, as the
  move keys do; Super+Shift+arrows send the window to the screen that way
  (Windows' chord).
- Super+Plus and Super+Minus step the scale of the desktop shown; Super+Ctrl
  with a scroll scales it.
- Quit takes a second press of its chord within a moment; the control
  socket's `quit` stays immediate for scripts.
- Screens go dark after `[session] screen-off-idle` minutes (10 by default),
  and a minute after the last input while the session is locked.
- wlr-output-management is in: wlr-randr, kanshi and wdisplays set a screen's
  mode, scale, position, transform and on/off at run time.

Out of this plan: keeping the canvas layout across logins, a window menu,
always-on-top, window rules, desktop names, the Super tap's default, a
now-playing panel, a low-battery warning and CI.

The contracts live in
[input/keyboard-and-pointer.md](../intents/input/keyboard-and-pointer.md),
[input/config-file.md](../intents/input/config-file.md),
[input/gestures.md](../intents/input/gestures.md),
[windows/window-management.md](../intents/windows/window-management.md),
[canvas/desktops.md](../intents/canvas/desktops.md),
[shell/settings.md](../intents/shell/settings.md),
[shell/notifications.md](../intents/shell/notifications.md),
[shell/lock.md](../intents/shell/lock.md),
[platform/outputs.md](../intents/platform/outputs.md) and
[platform/protocols.md](../intents/platform/protocols.md).

## Keyboard and input

- [x] VT switching while locked: Ctrl+Alt+F1…F12 match what the keymap produces (XF86Switch_VT_n) as well as the F-key, on every path; a unit test holds it
- [x] `[input]` in canvas.conf: layout, variant, model, options; repeat rate and delay; tap-to-click, the click method, disable-while-typing; mouse and touchpad speed and acceleration; left-handed — applied live to every device, defaults as today; a layout xkbcommon cannot compile is an error of its line
- [x] Shortcuts match the first layout's symbols too, and a recorded shortcut takes them, so Super+letter chords work while a non-Latin layout is active
- [x] An Input page in the settings window for the `[input]` settings
- [x] Super+Plus and Super+Minus step the desktop shown, Super+Ctrl with a scroll scales it, settling as the pinch does
- [x] The guide: Super+C and Super+V with the terminal keys they need, the five direction switches, the settings tabs

## Window switching and focus

- [x] An Alt+Tab window switcher: every window of every desktop in the order used, minimized ones included; Alt+Shift+Tab backwards; release to go there, Escape to stay
- [x] focus-left … focus-down, unbound by default, move the keyboard to the neighbouring window on the screen
- [x] After a close or a minimize the focus goes to the window last used on the screen the window was on; an unplugged screen gives up the focus of a window no other screen shows
- [x] The stacking order has one owner: a fullscreen raise and a map go through Focus

## Window moves and the canvas

- [x] Moving a window to a desktop belongs to the canvas: the restore box moves with it, a maximized or fullscreen window is fitted to where it lands, a board is left or joined; the move keys use it
- [x] move-to-desktop-1 … 9 on Super+Alt+1…9, making the desktop as Super+N does
- [x] move-to-screen-left … down on Super+Shift+arrows
- [x] A combine takes the source desktop's minimized windows too, and no window is silently left out of a board

## Tests the controls are owed

- [x] Scenarios for the controls none drove: Super+drag move and resize, Super+Q and Alt+F4, Super+W, the overview's arrows, Delete, M, N, +/−, the tab's ✕, the overview's 4-finger up and plain 2-finger pinch and scroll
- [x] A drag-and-drop between two clients in a scenario
- [x] An output unplugged mid-gesture in a scenario (a second headless output destroyed while a gesture is forwarded); it found the client was never told the gesture ended, now cancelled
- [x] Two outputs of different scale in a scenario, a popup opening across them
- [x] The harness runs one step by name and saves a screenshot at the first failure; checks of a screenshot or of a client's output wait for their condition

## Shell, media keys and plugin actions

- [x] Volume, mute, mic mute, brightness and media keys work by default, everywhere but the lock, and show the new level on screen
- [x] An `[actions]` section binds a chord to any plugin action; the settings window lists those lines below the commands
- [x] Super+I opens the settings window, in the normal view and in the overview
- [x] A notification its sender closes leaves the screen, and dismissed, expired and closed notifications are released
- [x] The brightness widget and panel show the backlight as it is after a change made anywhere
- [x] Quit asks first: its chord pressed again within a moment asks every window to close and quits once they have; windows still open are named in a hint and a further press quits
- [x] The power panel asks before Restart, Power off and Log out, logs out the way the quit chord does, and shows why a command failed
- [x] The lock screen finds the user's name without `$USER`
- [x] The app bar keeps its entries while the window list changes: terminals whose titles animate (agents' spinners) changed it about 20 times a second, and each change rebuilt every entry, the hovered one too, so the hover label jumped and clicks fell between rebuilds. Entries are keyed and kept in place, and a scenario hovers and clicks with a title changing 20 times a second

## Power and displays

- [x] Screens turn off after `[session] screen-off-idle`, a minute after the last input while locked, and back on at the next input; idle inhibitors hold it off
- [x] output-power-management, so idle daemons can turn screens off and on
- [x] The lid closed while another screen is on turns the built-in panel off, and opening it turns the panel back on
- [x] A screen plugged in starts on a desktop of its own
- [x] Screenshots are encoded and saved off the event loop; the sleep inhibitor is taken again after a wake without blocking it
- [x] wlr-output-management: mode, scale, position, transform and on/off set at run time by wlr-randr, kanshi and wdisplays, through the one owner of an output's state

## Protocols

- [x] keyboard-shortcuts-inhibit: a focused client that asks gets every chord but the VT switch; Super+Escape takes the shortcuts back
- [x] pointer-constraints: the pointer locks or confines to the focused surface at any zoom
- [x] text-input-v3 and input-method-v2: an input method types into the focused app, its popup beside the text cursor
- [x] security-context: a sandboxed client sees none of the privileged globals
- [x] protocols.md lists every global the compositor creates, with its policy

## Finishing

- [x] The shell watches its files through one inotify instance: one per watched path (about 190 per shell) ran the user's limit out under parallel scenarios, failing bar-plugin_settings and the compositor's canvas.conf watch
- [x] Every slice merged into one branch and `tools/check.sh` green
- [x] `tools/check.sh --sanitize` green
- [x] `tools/package.sh` green for both formats
- [ ] On screen, nested and on a TTY: Alt+Tab and the focus keys, the media keys and their level, screens off on idle and with the lid, fcitx5 typing into foot and Chrome, a game or a VM holding the pointer and the keys (the user)

## Decisions for the user

- [x] The default keys of focus-left … focus-down (decided: none; the actions are there to bind)
- [x] The normal view's four-finger sideways swipe driving the window switcher (decided: no; the slot stays free)
