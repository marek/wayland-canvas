# Plugins

> Owns the shell's plugin model: what a plugin is, where plugins are
> found, the config that enables them, the places they contribute to and
> the API they are written against. The compositor's half of that API is
> [../platform/ipc.md](../platform/ipc.md).

## Requirement

Everything the shell shows is a plugin: the top bar, each indicator and
its panel, the overview toolbar, sticky notes, the light/dark switch. A
plugin is an independent folder of QML and JavaScript, loaded because it
exists in a plugin directory or because the config names its directory,
and written against a documented API without changing the shell or the
compositor.

## Design considerations

- **Plugins run in the shell, not the compositor.** The shell (Quickshell:
  QML and JavaScript) loads them at run time. A plugin that fails to load
  is skipped and the rest keep working; nothing a plugin does can take the
  compositor down. What plugins need from the compositor goes over its
  control socket.
- **Presence is enough.** A folder with a valid manifest is loaded; the
  config only disables plugins, hides and orders contributions, adds
  directories and sets settings.
- **Plugins contribute to named places and call the API**; they never
  reach into another plugin. Everything a plugin contributes has a global
  name, `<plugin id>/<item id>`.
- **The bar is a plugin like any other**, so it can be replaced.
- **One watcher for every file the shell reloads on.** The shell runs
  `wayland-canvas watch` over its plugin directories and its own folder:
  one process on one inotify instance, which prints the path of each change
  and exits with the shell. A watch of its own per file would take an
  instance each, and a user's instances are few (128 by default), shared
  with every other program.

## Behavior

### A plugin

| Part | Rule |
|---|---|
| Folder | `<plugin directory>/<plugin id>/`; the id is lowercase and dotted (`canvas.network`) and equals the folder name |
| Manifest | `plugin.json`: `id`, `name`, `version`, `apiVersion`, `description`, `contributes`, `settings` (the declarations below) |
| Code | The QML components and JavaScript files the manifest names, relative to the folder |

What `contributes` may hold:

| Key | Each entry | Shown |
|---|---|---|
| `surfaces` | `id`, `entry`, `perOutput` | Top-level windows the plugin owns (the bar, the overview toolbar, note windows), or a part with no window of its own that runs from the shell's start to its end (the remote reconnect at login) |
| `barWidgets` | `id`, `entry`, `section` (`left`, `center`, `right`), `order`, optional `panel`, optional `description` (a line the settings window shows under the widget) | In the bar, whichever plugin provides it |
| `panels` | `id`, `entry` | Through the common trigger; the host gives the panel its id, which names the panel's layer surface, `wayland-canvas-panel-<id>` |
| `toolbarButtons` | `id`, `icon`, `label`, and one of `action`, `panel`, `menu` ([toolbar.md](toolbar.md)) | In the overview toolbar |
| `actions` | `id`, `entry` (a component whose `run(args)` performs it) | Wherever a button, a menu entry or the control socket's `action.run` names it |
| `settingsPages` | `id`, `entry`, `label`, `order` | A tab of the settings window after Input and before Plugins ([settings.md](settings.md)): the plugin's own page, made with its own `api` |

`apiVersion` is an integer. A plugin asking for a newer API than the shell
offers is not loaded.

### Settings a plugin declares

`settings` holds one entry per setting the plugin reads, and the settings
window builds its Plugins page from the entries alone
([settings.md](settings.md)), so no plugin's own choices need code in the
settings window. An entry is the default value on its own, or an object:

| Key | Meaning |
|---|---|
| `default` | The value when the config overrides nothing |
| `type` | `switch`, `choice`, `number` or `text`; without a type the setting is the plugin's own and shows nowhere |
| `label`, `description` | Its row's label and the smaller line under it |
| `group` | The section header it sits under, in declaration order |
| `choices` | For a `choice`: entries of `value`, `label` and an optional `description` |
| `min`, `max`, `step` | For a `number` |
| `order` | Its place within its group; equal orders keep declaration order |

A setting written from the window goes through `api.plugin.setSetting`,
which writes `plugins.<id>.settings` in the shell config and applies it at
once. A slider writes once, when the drag ends, not on every motion of it.

### Settings pages a plugin contributes

A plugin whose settings are more than declared switches, choices, numbers and
text (accounts it keeps, a connection it tests) contributes a page. `entry` is
a QML file compiled and staged with the rest of the plugin, so a plugin whose
page does not compile is skipped whole, and `label` is the tab's text (a
plugin without one is skipped too). Tabs follow `order`, then the page's global
name `<plugin id>/<page id>`, after Input and before Plugins.

The settings window makes the page's component when its tab is chosen and
drops it when another tab is, giving it the same two properties every time:

| Property | Holds |
|---|---|
| `api` | The `api` of the plugin that contributed the page, never another plugin's |
| `maxHeight` | The height a scrolling list may take: what the output leaves the card below the tabs and above the footer; the page keeps within it and scrolls what is longer |

The page's root is an item. The window sets its width to the card's and takes
its height from `implicitHeight`. The card is as wide as its tabs need, so the
tab row holds every label on one row; a label longer than its share elides.

### Where plugins are found

In this order; a plugin in a later directory replaces one with the same id
in an earlier one:

1. Built in: beside the shell — `<shell dir>/../plugins`, which is `plugins/`
   in the source tree and `<datadir>/wayland-canvas/plugins` when installed.
2. The user's: `$XDG_DATA_HOME/wayland-canvas/plugins` (default
   `~/.local/share/wayland-canvas/plugins`).
3. Each path in the config's `pluginPaths`.

### Config

`$XDG_CONFIG_HOME/wayland-canvas/shell.json` (default
`~/.config/wayland-canvas/shell.json`); every key is optional.

| Key | Meaning |
|---|---|
| `pluginPaths` | Extra plugin directories |
| `plugins.<id>.enabled` | `false` disables a found plugin |
| `plugins.<id>.settings` | Overrides of that plugin's setting defaults |
| `bar.layout.left`, `.center`, `.right` | Bar widget names in order; widgets not listed follow in their declared section and order |
| `bar.hidden` | Bar widget names (`canvas.agents/agents`) left out of the bar |
| `toolbar.order` | Toolbar button names in order |
| `toolbar.position` | The toolbar's edge: `right` (the default), `left`, `top`, `bottom` ([toolbar.md](toolbar.md)) |
| `appbar.position` | The app bar's edge: `left` (the default), `right`, `top`, `bottom`; the toolbar's own edge makes one shared strip ([app-bar.md](app-bar.md)) |
| `appbar.enabled` | `false` leaves the app bar off every screen |

Edits to the config, a plugin folder or a plugin's files apply while the
shell runs: the shell reloads with them. What the host writes itself — a
plugin setting, the mode, a change from the settings window
([settings.md](settings.md)) — applies at once without a reload, and
touches only what it changes: hiding or showing a bar widget adds or
drops that widget, and every other widget and open panel stays as it is.

### The common trigger

Opening a panel is one call, `api.panels.toggle(<panel name>, <anchor
item>)`; any widget, button or action can open any plugin's panel. One panel
is open at a time, and it closes on a click outside it, on Escape or on a
second toggle. A bar widget whose manifest names a `panel` opens it on click
without code of its own. A toolbar button names an `action` (it runs), a
`panel` (it opens beside the toolbar) or a `menu` (a list of label and
action entries opening beside the toolbar).

A panel and the widgets of its plugin read one state, which the plugin
holds once for the whole shell; a panel never reads the item that opened
it. So a panel opened by an action, by another plugin's button or by a
widget on another output shows what a click on its own widget shows.

An action also runs from outside the shell: the compositor's `action.run`
method pushes an `action` event, and the host runs the named plugin
action with its args ([../platform/ipc.md](../platform/ipc.md)) — so a
script or a keybinding can create a note without speaking to the shell.
A keybinding is a registry action that runs a plugin action (the media keys,
`settings`, the dismiss chords) or an `[actions]` line of `canvas.conf`
([../input/config-file.md](../input/config-file.md)); the compositor emits
the same `action` event for both. A name no plugin declares is logged once
by the host and does nothing else.

### The API

Every component a plugin contributes receives `api` as it is created, so
its first bindings and its `Component.onCompleted` already have it:

| Member | Offers |
|---|---|
| `api.plugin` | The manifest; `settings`, the defaults merged with the config; `setSetting(key, value)`, which writes the config |
| `api.storage` | A directory of the plugin's own under `$XDG_STATE_HOME/wayland-canvas/plugins/<id>/`: `read(name)` and `write(name, value)` for JSON, `readText(name)` and `writeText(name, text)` for any other file, `list(callback)` with the names of its files, and `remove(name)` |
| `api.panels` | `toggle`, `toggle`'s anchor re-aims an already-open panel (another tray icon's menu), `open`, `close`, and the name of the open panel |
| `api.actions` | `run(<action name>, args)`; `declared(<action name>)`, whether a plugin declares it |
| `api.theme` | `mode` (`light` or `dark`), `colors` for that mode, `setMode(mode)` ([theme.md](theme.md)) |
| `api.canvas` | A surface of the plugin's own on the plane: `place(<surface>, {x, y, width, height})` and `unplace(<surface>)`, in canvas coordinates, and for a drag the plugin hands to the compositor on a press, `move(<surface>, callback)` and `resize(<surface>, {edges, minWidth, minHeight}, callback)`, each answered with the rectangle at the release ([../platform/ipc.md](../platform/ipc.md)). What a plugin draws there is its own — the compositor places it and nothing more |
| `api.compositor` | The compositor's state (outputs and whether each shows the overview, desktops, windows, the theme mode, the recording and the restore at login), kept current by its events; `call(method, params, callback)`, answered once with `(result, error)`: `error` is null, or text, the compositor's own or `disconnected` when the socket went before the answer; and the events themselves ([../platform/ipc.md](../platform/ipc.md)) |
| `api.shell` | The shell config, live: `config`, `configPath`; every bar widget, hidden ones flagged (`barWidgets`: name, plugin name, section, order, description, hidden, and the `component` and `api` the bar makes it from), `barHidden(name)`, `setBarHidden(name, hidden)`; the overview toolbar's valid buttons in order (`toolbarButtons`: name, icon, label, and its `action`, `panel` or `menu`); the edge of the overview toolbar (`toolbarPosition`, `setToolbarPosition(edge)`) and of the app bar with its switch (`appBarPosition`, `appBarEnabled`, `setAppBarPosition(edge)`, `setAppBarEnabled(on)`), each with its default when the config names none; `pluginSettingsPages` and `setPluginSetting(plugin id, key, value)`, the declared settings the settings window renders; `settingsPages`, every plugin's contributed pages by `order` and then name (name, label, order, and the `component` and `api` the settings window makes each from). The host writes `shell.json` and applies the change at once, without a reload ([settings.md](settings.md)). These members are all a plugin sees of the host |

A surface (the bar, the toolbar) hosts other plugins' contributions: the bar
follows `api.shell.barWidgets` and the toolbar `api.shell.toolbarButtons`,
so a widget hidden or shown applies at once. A per-output surface is also
given `modelData`, the output it is on; any other surface gets the api alone.
An output that comes or goes makes or drops that output's per-output surfaces
and no other's: the bars of the outputs that stay keep their widgets and what
the widgets hold.

Plugins draw with the shell's UI kit, a QML module they import as
`WaylandCanvas.Ui`: the bar button, the panel card and its hero, section
headers and rows (a row takes a switch, a label or a control in a trailing
slot; a switch row is the common case), buttons in four kinds, pills,
meters, sliders, switches, tabs, choice rows, key chips, text and fields,
all coloured from `api.theme`, and the edge strip of the overview - its
window, slide, label chip and the placement of a card beside it - which the
toolbar and the app bar are both written on. A plugin sizes its panel with
the kit's metrics (`UiTheme.radius`, `rowInset`, `controlHeight`) rather
than literals, so the kit's look changes in one place. The host offers only
valid toolbar buttons: one naming none or more than one of `action`, `panel`
and `menu` is dropped when the plugins load.

### Built-in plugins

| Id | Contributes |
|---|---|
| `canvas.bar` | The top bar surface, one per output, hosting every bar widget |
| `canvas.launcher` | The logo widget, which opens the launcher |
| `canvas.clock`, `canvas.weather`, `canvas.tray`, `canvas.network`, `canvas.bluetooth`, `canvas.audio`, `canvas.brightness`, `canvas.power`, `canvas.agents` | A bar widget each, with its panel; `canvas.audio` also the actions `volume-up`, `volume-down`, `volume-mute`, `mic-mute`, `media-play-pause`, `media-next` and `media-previous`, `canvas.brightness` `brightness-up` and `brightness-down` ([bar.md](bar.md)) |
| `canvas.theme` | The light/dark switch, the right-most bar widget |
| `canvas.level` | The level card: a small surface per output with a glyph and a bar, shown for a moment on the screen under the cursor when a volume, mute or brightness change asks ([bar.md](bar.md)) |
| `canvas.toolbar` | The overview toolbar surface, hosting every toolbar button |
| `canvas.apps` | The app bar surface, one per output: every open app, and the jump to its window ([app-bar.md](app-bar.md)) |
| `canvas.notes` | Sticky notes: a toolbar button with a colour menu, and the notes |
| `canvas.settings` | The settings window: the gear toolbar button, its panel and the `toggle` action Super+I runs ([settings.md](settings.md)) |
| `canvas.remote` | Remote desktops: its button on the overview toolbar and the panel it opens, the remote desktop accounts, their passwords in the keyring, Connect, Disconnect and Test, the `connect` action that takes an account's id, and the reconnect at login ([../apps/remote-desktops.md](../apps/remote-desktops.md)) |
| `canvas.notifications` | The notification server: the popups, the bell widget with its history panel, and the dismiss and silence actions ([notifications.md](notifications.md)) |
| `canvas.polkit` | The password dialog an app asking for admin rights gets ([password-dialog.md](password-dialog.md)) |
| `canvas.lock` | The lock screen: the locker over every output and the `lock` action every trigger runs ([lock.md](lock.md)) |

## Error states, corner cases

- An invalid manifest, a too-new `apiVersion` or a QML error while loading:
  that plugin is skipped, with a log line naming it and the reason.
- A plugin loads whole or not at all: one contribution that fails (a file
  that does not compile, a bar widget without a valid section, a settings
  page without a label, a panel that does not instantiate) skips the plugin,
  and none of its other panels, actions, widgets, pages or surfaces stays
  registered.
- A config that is not valid JSON: the shell runs on the defaults and logs
  the reason, and nothing writes the file while it fails to parse; a
  change the host would have written (a setting, the mode) holds for the
  running shell only.
- A widget or button naming a panel or action that does not exist: the
  click does nothing, logged once.
- A plugin disabled or removed while its panel is open: the panel closes.
- No bar plugin loaded: the compositor runs without a bar; the launcher and
  the overview stay reachable by keyboard.

## Cross-links

- [../platform/ipc.md](../platform/ipc.md) - the compositor API over the
  control socket.
- [bar.md](bar.md) - the bar and its widgets.
- [app-bar.md](app-bar.md) - the app bar, a surface plugin like the bar.
- [settings.md](settings.md) - the window that renders declared settings.
- [../apps/launcher.md](../apps/launcher.md).
