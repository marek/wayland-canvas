# Gestures, mouse and keyboard

Every way of driving the canvas by hand: the touchpad gestures, the mouse and
the keyboard. Shortcuts and gesture choices are yours to change — see
[Configuration](configuration.md).

## Touchpad gestures

| Where | Gesture | Action |
|---|---|---|
| Normal | 3-finger swipe | **Hop** to the closest desktop in that direction, at its zoom; none that way → you stay put (a hint says so). A swipe never leaves the desktops: reach a free area from the overview, or look there with Super |
| Normal | 4-finger swipe up | Zoom out into the overview (follows your fingers; release early to cancel) |
| Normal | Super + 2-finger pinch | **Zoom** the desktop shown, following your fingers; it settles on 5 % steps. Windows keep their size; Super+Equal / Super+Minus step it 10 %, Super+0 returns to 100 % |
| Normal | Super + 2-finger scroll | **Look away**: the view pans, over windows too; double Super goes back to the view you left. Without Super a scroll is the window's, and nothing over empty canvas |
| Normal | Super + Ctrl + 2-finger scroll | **Zoom** the desktop shown in steps of 10 %, as the wheel does above |
| Overview | 3-finger swipe | Jump to the closest desktop in that direction; none that way → move one screen that way (free spot) |
| Overview | 4-finger swipe down | Zoom into the target |
| Overview | 4-finger swipe up | Zoom out further |
| Overview | 4-finger swipe left/right | Swipe the desktop under the pointer (or the target) away: **abandon** it; windows stay |
| Overview | 3-finger pinch out | **Tile** the windows of the desktop under the pointer (or the target) onto a one-shot board of slices |
| Overview | 3-finger pinch in | **Combine**: the nearest other desktop's windows move into this one (relative layout kept) |
| Overview | 2-finger pinch / scroll | Zoom / pan the overview |
| Overview | Super + 2-finger pinch | Zoom the desktop under the pointer (or the target); `0` returns the target to 100 % |

The finger counts are a setting: the `swipes` line of `[gestures]` in
`~/.config/wayland-canvas/canvas.conf` picks `three-finger-hops` (the table
above, the default), `four-finger-hops` (the same table with every 3 and 4
swapped: 4 fingers hop, 3 up open the overview, 3 down go in, 3 sideways
abandon, a 4-finger pinch tiles and combines) or `off` — no 3- or 4-finger
compositor gesture at all: in the normal view they are forwarded to the client
under the pointer like 2-finger ones, in the overview they do nothing.
`pinch-scale = off` in the same section makes a Super + 2-finger pinch a plain
pinch: the client's in the normal view, the overview's zoom in the overview.
The overview's help line names the gestures of the preset in force (keys only
under `off`).

## Mouse

| Where | Action | Result |
|---|---|---|
| Title bar | drag / double-click | Move (dragging a maximized window restores it) / maximize-restore |
| Title bar | `–` `☐` `✕` | Minimize, maximize/restore, close |
| Window edges/corners | drag | Resize |
| Anywhere | Super+left / Super+right drag | Move / resize |
| Empty canvas | Super + drag / Super + scroll | Look away (double Super goes back); without Super nothing moves |
| Normal view | Super + Ctrl + scroll | **Zoom** the desktop shown, 10 % a wheel notch, scrolling up zooming in |
| A game or virtual machine | locked or confined pointer | A window that asks holds the pointer while it has the pointer and the keyboard: a lock keeps the cursor still, a confinement keeps it inside the region; Super+drag still moves the window, and clicking another window frees the pointer |
| Overview | click desktop / window / empty canvas | Go there (empty canvas = free area) |
| Overview | drag a frame (tab or empty interior) | Reposition the desktop over the windows |
| Overview | drop a frame onto another | Combine them |
| Overview | right-click (two-finger tap or press) on empty canvas | New desktop at that spot |
| Overview | right-click a desktop's tab or its empty interior | Remove that desktop (its windows stay) |
| Overview | tab buttons ⊞ / ✕ | Tile / abandon |
| Overview | minimized shelf (bottom) | Restore that window |

## Keyboard

Super is the logo (Windows) key. Every shortcut is yours to change, in
`canvas.conf` (see [Configuration](configuration.md)) or by pressing the new
keys in the settings window; the table is the defaults. A chord can also run a
shell command (`[commands]`) or any plugin's action (`[actions]`, written
`<plugin id>/<action id>`), in the file or in the settings window. A lone tap of Super
runs nothing by default — it is a key any action can hold (`Super` in
`canvas.conf`) — and a double tap (`Super Super`) goes back from a look away.
VT switching (Ctrl+Alt+F1…F12) is fixed: in no file, and no chord can take it,
so the way out of a stuck session stays. Shortcuts are written on the first
layout of `keyboard-layout` ([Configuration](configuration.md)): with `us,ru`
on its Russian layout Super+T still runs the `Super+T` chord, and a chord
recorded there reads `Super+T` too. A window that asks to keep every
shortcut (a virtual machine, a remote desktop, a game) gets all the keys
while it has the keyboard — Super+T and Alt+Tab included, VT switching
excepted — and the shortcuts are back as soon as another window is focused.
When no other window can be reached (a fullscreen virtual machine), Super+Escape
takes the shortcuts back at once: a hint says "Shortcuts are back", and the
window keeps every key again when you focus it the next time.

| Default keys | Name in `canvas.conf` | Action |
|---|---|---|
| Super+Space | `launcher` | App launcher |
| Super+Return | `terminal` | Terminal |
| Super+C / Super+V | `copy` / `paste` | Copy / paste in the focused app: it is sent Ctrl+Insert / Shift+Insert (terminals need the setup below) |
| Super+Q, Alt+F4 | `close` | Close window |
| Super+M / Super+Shift+M | `minimize` / `restore` | Minimize / restore last minimized |
| Alt+Tab / Alt+Shift+Tab | `window-switcher` / `window-switcher-back` | Switch windows: hold Alt, Tab steps (Shift+Tab, arrows too), letting go goes, Return goes, Esc stays, a click goes. A quick Alt+Tab flips to the previous window |
| none | `focus-left` … `focus-down` | Give the keyboard to the nearest window in that direction on this screen; bind them in `canvas.conf` or the settings window |
| Super+arrows | `snap-left` … `snap-down` | Step the focused window's slice on a tiled desktop (Super+Up maximizes on a floating one) |
| Super+F | `fullscreen` | Fullscreen |
| Super+Tab, Super+W | `overview` | Toggle overview |
| Super+Ctrl+arrows | `hop-left` … `hop-down` | Go to the desktop in that direction (none that way: stay) |
| Super+Ctrl+Shift+arrows | `move-left` … `move-down` | Move the focused window to that desktop and follow |
| Super+Alt+1…9 | `move-to-desktop-1` … `move-to-desktop-9` | Move the focused window to desktop N and follow (made beside desktop 1 when it does not exist) |
| Super+Shift+arrows | `move-to-screen-left` … `move-to-screen-down` | Move the focused window to the screen in that direction, to the same place in its view; nothing when there is no screen that way |
| Super+Alt+arrows | `pan-left` … `pan-down` | Look a third of a screen away |
| Double Super | `pan-back` | Back to the view you looked away from |
| Super+Ctrl+D / Super+Ctrl+F4 | `pin-desktop` / `abandon-desktop` | Make the current view a desktop / abandon the current desktop |
| Super+T | `tiling` | Tile the current desktop (or view) |
| Super+1…9 | `desktop-1` … `desktop-9` | Go to desktop N |
| Super+0 | `zoom-reset` | Return the desktop shown, or a free area, to 100 % |
| Super+Equal / Super+Minus | `zoom-in` / `zoom-out` | Zoom the desktop shown 10 % in or out, 25 % to 200 % (Super+Plus and the keypad's + and − too); a free area is pinned as a desktop first |
| Super+Shift+3 / 4 / 5 | `shot-screen` / `capture-pick` / `capture-toolbar` | Whole-screen shot / the capture picker / the capture toolbar (Ctrl on a shot: clipboard) |
| Print / Shift+Print / Alt+Print | `capture-pick` / `shot-screen` / `record-stop` | The capture picker / whole-screen shot / stop a recording, else the toolbar on its recordings |
| Super+I | `settings` | Open the settings window (again: close it), in the normal view and in the overview |
| Super+L | `lock` | Lock the screen (the password is your login one, through PAM) |
| Super+N / Super+Shift+N | `notifications-dismiss` / `notifications-dismiss-all` | Take the newest notification popup, or every one, off the screen |
| Super+Ctrl+N | `night-light` | The night light on or off |
| Volume, mute and microphone keys | `volume-up` / `volume-down` / `volume-mute` / `mic-mute` | Speakers 5 % up or down, muted; the microphone muted. The new level shows on the screen your pointer is on |
| Brightness keys | `brightness-up` / `brightness-down` | The screen 5 % brighter or dimmer (never fully dark), with its level on screen |
| Play/pause, next, previous keys | `media-play-pause` / `media-next` / `media-previous` | Control the music player that is playing (any MPRIS player) |
| Super+Shift+E, Ctrl+Alt+Backspace | `quit` | Quit, asking first: a hint names the chord; press it again within a few seconds and every window is asked to close, then the session ends. Windows that stay open are counted in a hint, and one more press quits at once |
| Overview: arrows, Return, Escape, Delete, T, M, N, 0, +/- | `[overview]`: `hop-left` … `leave` | Jump, enter, back, abandon, tile, combine, new desktop, target back to 100 %, zoom; Super+Tab / Super+W leave |

### Copy and paste in a terminal

GTK, Qt, Chrome and Electron apps take Ctrl+Insert (copy) and Shift+Insert
(paste) natively. A terminal has to be set to: stock foot binds Shift+Insert
to the primary selection and Ctrl+Insert to nothing. In
`~/.config/foot/foot.ini`, point both at the clipboard and take the primary
paste off Shift+Insert; middle-click still pastes the primary selection:

```
[key-bindings]
clipboard-copy=Control+Shift+c XF86Copy Control+Insert
clipboard-paste=Control+Shift+v XF86Paste Shift+Insert
primary-paste=none
```

## See also

[Concepts](concepts.md) for what the gestures move you between, and
[Configuration](configuration.md) for changing any of these defaults.
