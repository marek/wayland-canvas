# Restore at login

> Owns what a login brings back: the choice that decides it, what a saved
> session holds, when the state is saved, how apps are reopened and their
> windows put back, and the session-management protocol's part in it. What a
> login starts besides the compositor is
> [session-services.md](session-services.md)'s; where a window goes when
> nothing restores it is
> [../windows/window-management.md](../windows/window-management.md)'s.

## Requirement

A login can bring back the session the last one ended with: the desktops
with their scale and tiling, each screen's view, and the apps, reopened, each
window back in its place on the canvas at its size and in its state. The
Session page of the settings window chooses what a login brings back: what
was open when the last session ended, a session saved on purpose, or nothing.

## Design considerations

- **Standard where a standard exists.** An app that speaks
  xdg-session-management-v1 names each of its windows and asks for it back by
  that name, and gets exactly its place. Apps are reopened through the XDG
  desktop entries their app ids name, on the launcher's own launch path
  ([../apps/desktop-entries.md](../apps/desktop-entries.md)). Every other
  app's windows are matched to their places by the app they belong to, so no
  app needs anything private to wayland-canvas to come back.
- **The state is the one the session ended with.** It is kept current while
  the session runs, saved again before any window is asked to close, and
  frozen from then on: windows closing as the session ends, and clients dying
  under a shutdown, never leave it, and a crash or a power cut loses only its
  last few seconds. A shutdown that is called off ends nothing: the freeze
  lifts.
- **A window's place is its canvas position.** Its desktop and its board are
  derived from it when it comes back, as at any other time
  ([../canvas/desktops.md](../canvas/desktops.md)). The desktops come back
  before any window maps, so a window lands on the desktop and in the slice
  it left.
- **The login's alone.** A nested or headless run shares the user's files
  with the login that owns them, and reopening the user's apps inside it
  would start them twice; like the services a login starts
  ([session-services.md](session-services.md)), saving and restoring belong
  to the login.
- **Inside an app is the app's.** Its documents, tabs and terminal commands
  come back when the app restores them itself; the compositor reopens the app
  and places its windows.
- **Only a restore puts a window back at its canvas place.** An app that asks
  for a window back through the protocol on an ordinary launch gets its size
  and state, and opens where the user is looking: a place from another
  session would put it out of sight.

## Behavior

### The choice

| `[session] restore` | A login |
|---|---|
| `logout`, the default | Brings back the state the last session ended with |
| `saved` | Brings back the session saved last with Save now |
| `off` | Reopens no app: the canvas starts fresh, desktop 1 alone, as at a first start |

The Session page shows the three as one choice, with Save now beside the
saved one and the time of the last save
([../shell/settings.md](../shell/settings.md),
[../input/config-file.md](../input/config-file.md)).

Log out from the power panel asks first, and the question carries a switch,
"Reopen these windows next time", on when the choice is `logout`. It decides
the next login alone: on, that login brings back the state at this logout
whatever the choice; off, it brings back the saved session when the choice
is `saved`, and reopens no app otherwise. The logins after it follow the
choice again. A logout that asks no question, the quit chord's or a
script's, leaves the choice to decide
([../shell/bar.md](../shell/bar.md), [../platform/ipc.md](../platform/ipc.md)).

### What a saved session holds

| Part | Holds | Comes back |
|---|---|---|
| Desktops | Each frame: its number, scale, tiling switch and board; not the desktop a fullscreen window holds for itself, which that window makes again | Before any window maps |
| Views | Each screen's camera, by the output's name | When that screen comes up, at startup or plugged in later, once per name; a screen with no saved view starts as at any other time ([../platform/outputs.md](../platform/outputs.md)) |
| Apps | Each app with a window open, as the desktop entry its app id names | Reopened through the launcher's path: the entry's Exec without file arguments, `Terminal=true` honoured; an app an autostart entry starts is not started again, and an app with no desktop entry is not started |
| Windows | Every window but a dialog, menu or tooltip: its app id (an X11 window's class) and title, the canvas box of its own geometry (a maximized or fullscreen window's is the box it restores to), its mode, minimized, its slice, the stacking order, which one had the focus | As each window maps, by the matching below |

### Reopening the apps

Each saved app is looked at in the order it was saved, by the entry its app id
names ([../apps/desktop-entries.md](../apps/desktop-entries.md)):

| An app | The restore |
|---|---|
| That an autostart entry starts at this login | Does not start it: the entry's app id, or the app id itself, names an autostart entry that is not left out. Its windows take their places by the app id as the login brings them |
| With a desktop entry | Starts it through the launcher's launch path: the entry's Exec without file arguments, inside the terminal command when `Terminal=true`. The launch goes into the launch trace with the saved app it stands for |
| With no desktop entry | Does not start it. A window of it that opens while the restore lasts still takes its place, by the app id |
| Whose start fails | Its places are dropped; the other apps come back |

### Matching a window to its place

| Order | Rule |
|---|---|
| 1 | The protocol: an app that asks for a window back by its name in its session gets that window's place |
| 2 | The launch trace: a window whose process, or an ancestor, the restore launched, within a time of the launch (a constant in `src/core/config.h`), takes its app's next place, a matching title first ([../windows/window-management.md](../windows/window-management.md) traces a launch from the overview the same way) |
| 3 | The app id: a window that cannot be traced to a launch (started over D-Bus, handed to an instance already running, or an app with no desktop entry started by hand) takes a remaining place of its app |
| 4 | Anything else is a new window |

Each place is taken once. The restore lasts until every reopened app has its
windows back or a time has passed (a constant in `src/core/config.h`), and
the places still unclaimed are then dropped.

| A window saved | Comes back |
|---|---|
| At a canvas box | At that box |
| Maximized, fullscreen | By their own rules where its box is: fullscreen over other windows on a desktop of its own, once every window is back and with the screens staying where the saved views put them ([../windows/window-management.md](../windows/window-management.md)) |
| Minimized | On the shelf |
| In a slice | In that slice of its desktop's board |
| In the stack | In the saved stacking order, the focus on the window that had it |

### When it is saved

| Moment | Saved |
|---|---|
| While the session runs | After each change, at most once every few seconds (a constant in `src/core/config.h`) |
| While a restore lasts | The changes are not written: the file stays as the login found it, so a window that has not come back is not lost from it, and the first write after the restore ends takes the restored canvas |
| Log out, the quit chord's asking path, `quit` | Before any window is asked to close ([../platform/ipc.md](../platform/ipc.md)) |
| A shutdown or restart from anywhere: the power panel, `systemctl`, the power button | On logind's `PrepareForShutdown(true)`: the state is saved and frozen, and logind is let go on as soon as the file is written. The compositor holds a delay lock for the shutdown from the start of the login, so the save is made while every client is still alive |
| A shutdown called off (`PrepareForShutdown(false)`) | Nothing at once: the compositor takes the delay lock again and the freeze lifts, so the state is kept current again, the changes made since the shutdown began included |
| SIGTERM or SIGINT to the compositor | Nothing new: the state freezes as the last write left it, because a system stopping the session signals the clients with the compositor, and a snapshot taken then would record windows already gone |
| Save now | The saved session alone |

### Files

| File | Holds |
|---|---|
| `$XDG_STATE_HOME/wayland-canvas/session.json` | The state the last session ended with, kept current while it runs, and the next login's switch when the logout gave one, used once and then dropped (`$XDG_STATE_HOME` is `~/.local/state` when unset) |
| `$XDG_STATE_HOME/wayland-canvas/saved-session.json` | The session saved with Save now |
| `$XDG_STATE_HOME/wayland-canvas/app-sessions.json` | The protocol's sessions: each app's session id, its windows' names and places, kept across logins up to a bound (a constant in `src/core/config.h`), the oldest dropped first |

Each is written whole and renamed into place, so a crash mid-write leaves the
last good file.

## Error states, corner cases

- **An app that is gone or fails to start**: its places are dropped, and the
  other apps come back.
- **An app that opens fewer windows than it had**: the places left are
  dropped when the restore ends; one that opens more gets the rest as new
  windows.
- **A screen not plugged in**: its view is skipped; the desktops and windows
  it showed stay on the canvas where they were.
- **A file that cannot be read**: it is set aside beside itself, a log line
  names it, and nothing is reopened from it.
- **A window that maps after the restore ended**: a new window.
- **An app started by hand while the restore lasts**: its window takes a
  remaining place of its app, as a reopened one would.
- **Two clients asking for one protocol session**: the newer takes it, and
  the older one's session is replaced.
- **A login without logind's help at a shutdown**: with no system bus, no
  logind session or a build without logind, a shutdown saves nothing new and
  the state is as the last write left it. A delay lock logind refuses leaves
  the save unprotected: it is still made on `PrepareForShutdown`, but logind
  does not wait for it.

## Cross-links

- [session-services.md](session-services.md) — what a login starts, and the
  autostart entries a restore does not start twice.
- [../windows/window-management.md](../windows/window-management.md),
  [../canvas/desktops.md](../canvas/desktops.md) — placement, states and
  boards.
- [../apps/desktop-entries.md](../apps/desktop-entries.md),
  [../apps/launcher.md](../apps/launcher.md) — the entries and the launch
  path.
- [../shell/settings.md](../shell/settings.md),
  [../input/config-file.md](../input/config-file.md) — the choice.
- [../platform/protocols.md](../platform/protocols.md) —
  xdg-session-management-v1.
