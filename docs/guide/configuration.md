# Configuration

Everything you can change without rebuilding: keyboard shortcuts and gesture
choices in `canvas.conf`, the settings window that edits the same file, the
shell's `shell.json`, and what stays compile-time.

## canvas.conf

`~/.config/wayland-canvas/canvas.conf` ($XDG_CONFIG_HOME respected) holds
every keyboard shortcut and the touchpad gesture choices. The first run
writes it with every default, commented, so the file is the list of what
can change; a missing line means the default, `none` leaves an action
without keys, and saving it — written in place or renamed over, as editors
do — applies it to the running session at once. A line that cannot apply
(an unknown action or value, a chord that does not parse or is not allowed
there) is ignored with its line number, logged, and the first shows as a
hint on every screen; everything else applies.

```
[shortcuts]
launcher = Super+Space
terminal = Super+Return

[overview]
go = Return, KP_Enter

[commands]
# Super+B = foot --hold

[actions]
# Super+Shift+M = canvas.audio/volume-mute

[gestures]
swipes = three-finger-hops
pinch-scale = on

[input]
keyboard-layout = us,ru
keyboard-options = grp:alt_shift_toggle
```

A chord written for one action is taken from any other that holds it only
by default, so a rebinding never collides with a default the file does not
show. Outside the overview a chord needs Super, Ctrl or Alt, or a key that
types nothing (the function, media and Print keys); in the overview any
chord works. In `[commands]` the chord runs its command through `/bin/sh`,
as the terminal shortcut runs its own. In `[actions]` the chord runs a
plugin's action, written `<plugin id>/<action id>` — any action a plugin
declares, such as `canvas.audio/volume-mute` or `canvas.notifications/notifications-dismiss-all`;
the shell logs a name no plugin declares and does nothing else.

## Gesture and session settings

`[gestures]` and `[session]` hold one choice per line, each with the values
below; `swipes` and `pinch-scale` say what the gestures do, the five after
them which way each one moves.

| Key | Takes | Default |
|---|---|---|
| `swipes` | `three-finger-hops` (3 fingers hop, 4 open the overview), `four-finger-hops` or `off` (the clients get 3 and 4 fingers) | `three-finger-hops` |
| `pinch-scale` | a Super + 2-finger pinch scales a desktop: `on` or `off` | `on` |
| `mouse-scroll` | which way the mouse wheel scrolls apps: `natural` or `traditional` | `natural` |
| `touchpad-scroll` | which way the touchpad scrolls apps: `natural` or `traditional` | `natural` |
| `pan` | which way Super + scroll looks around: `natural` or `traditional` | `natural` |
| `overview-swipe` | the swipe that opens the overview: `up` or `down` | `up` |
| `hop-swipe` | which way a swipe hops: `toward` the fingers or `away` | `toward` |
| `lock-idle` | minutes of idleness before the screen locks, or `off` | `5` |
| `screen-off-idle` | minutes of idleness before the screens turn off, or `off` | `10` |
| `night-light` | warm the screen: `on` or `off` | `off` |
| `night-light-temperature` | the night light's colour temperature, 1000 to 6500 K | `4000` |
| `restore` | what a login brings back: `logout` (what was open when the last session ended), `saved` (the session saved with Save now) or `off` (nothing) | `logout` |

What `restore` brings back, Save now and the switch at log out are in
[Restore at login](session.md#restore-at-login).

## Keyboard and pointer settings

The `[input]` section sets the keyboard and the pointing devices. A change
applies at once to every device and to ones plugged in later. Every key is
optional, and a missing line means the default below.

| Key | Takes | Default |
|---|---|---|
| `keyboard-layout` | xkb layout names, comma separated: `us,ru` | empty: the system's default, which honours `XKB_DEFAULT_LAYOUT` |
| `keyboard-variant` | one variant per layout, in the layouts' order: `dvorak` | empty |
| `keyboard-model` | an xkb model: `pc105` | empty |
| `keyboard-options` | xkb options, comma separated: `grp:alt_shift_toggle,caps:escape` | empty |
| `repeat-rate` | keys per second while one is held, or `off` | `25` |
| `repeat-delay` | ms before a held key repeats | `600` |
| `tap-to-click` | `on` or `off` | `on` |
| `touchpad-click` | `fingers` (two fingers a right click, three a middle click) or `areas` (the pad's bottom-right corner is the right button) | `fingers` |
| `disable-while-typing` | `on` or `off` | `on` |
| `mouse-speed`, `touchpad-speed` | -100 (slowest) to 100 (fastest) | `0` |
| `mouse-acceleration`, `touchpad-acceleration` | `adaptive` or `flat` | `adaptive` |
| `left-handed` | swap the left and right buttons: `on` or `off` | `off` |

Keyboard names xkbcommon cannot compile are an error of their line, shown
like any other bad line, and the keyboard keeps the layout it had.

## The settings window

The gear button in the overview toolbar, or Super+I, opens the settings
window, a panel of tabs (Plugins shows only while a plugin declares
settings, and a plugin may add a tab of its own after Input). It edits the
same `canvas.conf`, so the two never disagree, and records a new shortcut by
pressing it:

| Tab | Sets | Written to |
|---|---|---|
| Shortcuts | Every keyboard shortcut — click a row and press the new chord (Esc cancels); Reset restores the defaults, Clear leaves the action without keys; a chord another action holds is taken from it, and the row says where it came from. Below them, commands: a chord and a shell command line each; and plugin actions: a chord and the `<plugin id>/<action id>` it runs | `canvas.conf` |
| Gestures | The swipe preset (three- or four-finger hops, or off), the pinch-to-scale switch and the five direction switches: mouse and touchpad scrolling, looking away, the overview swipe and the hops | `canvas.conf` |
| Session | What a login brings back: reopen what was open at logout, open the saved session (with Save now beside it and the time of the last save) or reopen nothing; how long the screen may idle before it locks and before the screens turn off (never is one of the choices for each); and the night light's switch and temperature | `canvas.conf` |
| Toolbar | The edge the overview toolbar sits on: right, left, top or bottom | `shell.json` |
| Bar | Which bar widgets show, every one by section with a switch | `shell.json` |
| Input | The keyboard's layouts, variants, model and options, and the key repeat; the touchpad's tapping, click method, typing pause, speed and acceleration; the mouse's speed and acceleration; left-handed buttons. A line the file refuses shows under its row | `canvas.conf` |
| A plugin's own | A tab a plugin adds after Input, with whatever that plugin lets you set; Remote is one, the remote desktop accounts ([Remote desktops](remote-desktops.md)) | Where that plugin keeps it |
| Plugins | The settings each plugin declares, plugin by plugin | `shell.json` |

A change applies at once and is written to the file that holds it; a hand
edit of either file shows in the window while it is open. The footer names
both files.

## The shell's config

The shell's own settings — which bar widgets show, the toolbar's edge — are
its `shell.json` at `$XDG_CONFIG_HOME/wayland-canvas/shell.json`:
`plugins.<id>.enabled: false` turns a plugin off, `bar.layout` and
`toolbar.order` arrange widgets and buttons, and edits to it or to a plugin
apply while the shell runs. See [The shell and its plugins](shell.md) for
the plugins themselves.

## Compile-time settings

Sizes, colours and tuning stay compile-time in `src/core/config.h`
(dwl-style: edit and rebuild).

## See also

[Gestures, mouse and keyboard](controls.md) for the defaults these files
change, and [Working on wayland-canvas](development.md) for rebuilding.
