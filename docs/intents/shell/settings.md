# Settings window

> Owns the settings window: where it opens, its pages, how a shortcut is
> recorded, and what each page writes. The file most of it edits is
> [../input/config-file.md](../input/config-file.md); the shell's own config
> is [plugins.md](plugins.md)'s.

## Requirement

A gear button in the overview toolbar opens the settings: every keyboard
shortcut, set by pressing it; the swipe preset, the pinch switch and the
scroll direction; the keyboard layouts and key repeat, the touchpad's and the
mouse's speed and clicking; the toolbar's edge; which bar widgets show; what a
login brings back. A change applies at once and is written to the file that
holds it, and a hand edit of that file shows in the window while it is open.

## Design considerations

- **A shortcut is set by pressing it.** The compositor records the chord
  (`shortcut.capture`, [../platform/ipc.md](../platform/ipc.md)), so the chord
  runs nothing while it is being set — not even the shortcut it already is —
  and no app sees it.
- **Gestures are chosen, not recorded**: a few presets, each keeping the
  gesture vocabulary whole ([../input/gestures.md](../input/gestures.md)).
- **A plugin's settings come from its manifest, not from this window.** A
  plugin declares what it can be asked ([plugins.md](plugins.md)) and the
  window renders it; nothing here knows any plugin by name, so a new
  plugin's choices arrive in settings with the plugin.
- **A plugin may add a page of its own.** What a switch, a choice, a number
  or a text field cannot say (accounts a plugin keeps, a connection it
  tests) is a page the plugin contributes ([plugins.md](plugins.md)). The
  window shows it as a tab and builds it with that plugin's own `api`,
  never another's; it names no plugin and draws nothing for one.
- **The window is a plugin**, `canvas.settings`, like the rest of the shell
  ([plugins.md](plugins.md)): it changes the compositor only through the
  control socket and the shell only through the host.
- **The files stay the truth.** The window keeps nothing of its own: it shows
  what the files say and writes them.

## Behavior

| Subject | Rule |
|---|---|
| Opening | The gear button in the overview toolbar ([toolbar.md](toolbar.md)); the window is a panel beside it, through the common trigger. The `settings` action (Super+I, which reaches the overview too) opens it in either view, hanging from the top centre of the output the cursor is on, and closes it when it is open |
| Closing | As any panel: a click outside, Escape, a second click of the gear, leaving the overview. Closing while a shortcut is being recorded cancels the recording |
| Pages | Tabs: Shortcuts, Gestures, Session, Toolbar, Bar, Input, a tab for each page a plugin contributes (in the pages' `order`, then name), and Plugins while any plugin declares settings; a footer names the two files. The card is as wide as its tabs need, so every label stays on the one row, but never wider than the room the output leaves it: beside the toolbar's strip, between the output's margin and the gap to the strip; from the top centre, between the two margins. Past that the tabs' shares narrow together, equally, and a label longer than its share ends in an ellipsis; the card never reaches the strip or leaves the output, and every tab still takes its click |
| Where a setting lives | What two surfaces must agree on — the edges the overview's strips take — is the shell config's own (`toolbar.position`, `appbar.*`) and sits on the Toolbar page; what one plugin alone reads is that plugin's, declared in its manifest and rendered from it |

| Page | Holds | Writes |
|---|---|---|
| Shortcuts | The file's errors first, if any. Then every action by group in the bindings table's order, the overview's last: its label and its keys, or None. A click records new keys; reset puts the defaults back; clear leaves it without keys. Then the commands: each one's keys, recorded the same way, and its command line; add and remove. Then the plugin actions: each one's keys and the `<plugin id>/<action id>` it runs, added, edited and removed the same way; a row whose action no plugin declares says so | `canvas.conf`: `[shortcuts]`, `[overview]`, `[commands]`, `[actions]` |
| Session | What a login brings back, one choice of three: what was open when the last session ended, the session saved with Save now, or nothing; Save now sits beside the saved choice with the time of the last save, or a line saying none was saved ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)). The minutes of idleness before the screen locks, or never ([lock.md](lock.md)), and before the screens turn off, or never ([../platform/outputs.md](../platform/outputs.md)); the night light's switch and temperature ([../render/night-light.md](../render/night-light.md)). The list scrolls | `canvas.conf`: `[session]`; Save now writes the saved session through the compositor, not the file |
| Gestures | The three swipe presets, a line each saying what it does; the switch "Pinch to scale a desktop (Super + 2 fingers)"; then the directions, a two-way choice each with a line saying which way it moves: the mouse wheel and the touchpad, each natural or traditional; looking away, natural or traditional; the overview swipe, up or down; the hops, toward the fingers or away from them ([../input/gestures.md](../input/gestures.md)) | `canvas.conf`: `[gestures]` |
| Toolbar | The toolbar's edge: right, left, top or bottom; then the app bar's switch and its own edge, left by default ([app-bar.md](app-bar.md)) | `shell.json`: `toolbar.position`, `appbar.enabled`, `appbar.position` |
| Bar | Every bar widget by section, in bar order, with a switch; a widget that hides itself without a source says when it shows | `shell.json`: `bar.hidden` |
| Input | The keyboard: a text field each for the layouts, the variants, the model and the options (Enter or leaving the field saves it), and the key repeat's rate and delay as numbers. The touchpad: tap to click, the click method (by fingers or by area), pausing while typing, the pointer speed on a slider and the acceleration (adaptive or flat). The mouse: its speed and acceleration the same way. Left-handed. A line the file or a write refused (keyboard names xkbcommon cannot compile, a number out of range) shows under its row ([../input/config-file.md](../input/config-file.md)). The list scrolls | `canvas.conf`: `[input]` |
| A plugin's page | Whatever the plugin draws: the tab's label is the plugin's, the page is made when its tab is chosen with the plugin's own `api` and the list height the card leaves, and a list longer than that scrolls inside the card | What the plugin writes; the window writes nothing for it |
| Plugins | Every plugin's declared settings, plugin by plugin and group by group in declaration order, a header naming each: a switch, a choice, a number or a text field per entry, with its label and description ([plugins.md](plugins.md)). The window names no plugin of its own; one page holds them all, so a new plugin's settings cost the window nothing | `shell.json`: `plugins.<id>.settings` |

### Recording a shortcut

| Input | What happens |
|---|---|
| A click on the action's row | The row says "Press the new keys — Esc cancels"; from then on the compositor takes every key until a chord is pressed |
| A chord | It replaces that action's keys; a chord another action, command or plugin action held is taken from it, and the row says where it came from |
| Super pressed and released alone | The tap, `Super`, once the double-tap interval has passed without a second |
| Super tapped twice within that interval | The double tap, `Super Super` |
| Esc alone | Cancels; the keys stay |
| A chord not allowed for the action | The row says why (a typing key without Super, Ctrl or Alt); the keys stay |

## Error states, corner cases

- **The file changed by hand while the window is open**: the window shows the
  new state at once, its errors included.
- **The file unwritable**: the change fails on its row with the reason.
- **Save now refused**: the login choice's rows say why.
- **A page that cannot be made** (a component that needs more than `api` and
  `maxHeight`): its tab is empty and the shell logs it; the other tabs are
  not affected.

## Cross-links

- [../input/config-file.md](../input/config-file.md) — the file, its
  resolution and its edits.
- [../workspace/restore-at-login.md](../workspace/restore-at-login.md) — the
  login's choice and Save now.
- [../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md) — the
  actions and their default keys.
- [../input/gestures.md](../input/gestures.md) — the presets.
- [toolbar.md](toolbar.md) — the gear's toolbar and its edges.
- [bar.md](bar.md) and [plugins.md](plugins.md) — the widgets and the shell's
  config.
- [../platform/ipc.md](../platform/ipc.md) — the socket methods the window
  uses.
