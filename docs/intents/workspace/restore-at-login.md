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
  last few seconds. A shutdown that is called off, or a log out whose windows
  stay open until its hint lapses, ends nothing: the freeze lifts.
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
- **One launch per real process, not per window.** A terminal's every window
  is its own process, so a restore starts it once for each one; an app that
  opens several windows from the one process it starts (a mail app's inbox
  and compose, or several toplevels of one launch) is started once, its own
  activation opening the rest, the way the launch trace already lets one
  launch claim more than one place.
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
choice again. A logout that gives no switch leaves the choice to decide: the
quit chord's, a script's, and the power panel's when it could not read the
settings, in which case its question has no switch
([../shell/bar.md](../shell/bar.md), [../platform/ipc.md](../platform/ipc.md)).

### What a saved session holds

| Part | Holds | Comes back |
|---|---|---|
| Desktops | Each frame: its number, scale, tiling switch and board; not the desktop a fullscreen window holds for itself, which that window makes again | Before any window maps |
| Views | Each screen's camera, by the output's name | When that screen comes up, at startup or plugged in later, once per name; a screen with no saved view starts as at any other time ([../platform/outputs.md](../platform/outputs.md)) |
| Apps | Each app with a window open, as the desktop entry its app id names | Reopened once for each of its own processes: a terminal's every window is its own process and so its own launch, several windows of one process (a singleton app's own activation) folded into the one. `Terminal=true` honoured; an app an autostart entry starts is not started again, and an app with no desktop entry is not started |
| Windows | Every window but a dialog, menu or tooltip: its app id (an X11 window's class) and title, the canvas box of its own geometry (a maximized or fullscreen window's is the box it restores to), its mode, minimized, its slice, the stacking order, which one had the focus, and which of the app's own processes drew it | As each window maps, by the matching below |

### Reopening the apps

Each saved app is looked at in the order it was saved, by the entry its app id
names ([../apps/desktop-entries.md](../apps/desktop-entries.md)):

| An app | The restore |
|---|---|
| That an autostart entry starts at this login | Does not start it: the entry's app id, or the app id itself, names an autostart entry that is not left out. Its windows take their places by the app id as the login brings them |
| With a desktop entry | Starts it once for each of its own processes, through the launcher's launch path: the entry's Exec without file arguments, inside the terminal command when `Terminal=true`. Each launch goes into the launch trace with the saved app it stands for |
| With no desktop entry | Does not start it. A window of it that opens while the restore lasts still takes a place, by the app id |
| Whose start fails | Keeps the places its other launches can still take; dropped only once every launch of it has failed |

The apps start once the session's environment is in place, as every client the
compositor starts does: `XDG_CURRENT_DESKTOP` and `WAYLAND_DISPLAY` as every
client sees them, and the display handed to the services the session bus and
the user manager start ([session-services.md](session-services.md),
[../platform/protocols.md](../platform/protocols.md)). An app started before
would take whatever the login manager left, and a portal or an app started over
D-Bus would not name this display.

### Matching a window to its place

| Order | Rule |
|---|---|
| 1 | The protocol: an app that asks for a window back by its name in its session takes the place of its app whose box, mode, minimized and slice are the ones its name holds ([The protocol](#the-protocol)) |
| 2 | The launch trace: a window whose process, or an ancestor, the restore launched, within a time of the launch (a constant in `src/core/config.h`), takes its app's next place, a matching title first ([../windows/window-management.md](../windows/window-management.md) traces a launch from the overview the same way) |
| 3 | The app id: a window that cannot be traced to a launch (started over D-Bus, handed to an instance already running, or an app with no desktop entry started by hand) takes a remaining place of its app |
| 4 | Anything else is a new window |

Each place is taken once. The restore lasts until every reopened app has its
windows back or a time has passed (a constant in `src/core/config.h`; with no
timer to measure it the restore ends at once), and the places still unclaimed
are then dropped: the places of an app that was not
reopened do not hold it, and a restore that reopened no app waits the time for
the windows of the others. A place whose state a name of the protocol holds
(rule 1) does hold it, whether its app was reopened or not: an app that names
its windows has asked for them back, and an app the restore did not start,
such as a remote desktop session the shell connects
([../apps/remote-desktops.md](../apps/remote-desktops.md)), brings them when
it is up. A window with no app id has no place: nothing could match it.

| A window saved | Comes back |
|---|---|
| At a canvas box | At that box |
| Maximized, fullscreen | By their own rules where its box is: fullscreen over other windows on a desktop of its own, once every window is back and with the screens staying where the saved views put them ([../windows/window-management.md](../windows/window-management.md)) |
| Minimized | On the shelf |
| In a slice | In that slice of its desktop's board |
| In the stack | In the saved stacking order, the focus on the window that had it |

### What a restore reports

The control socket's state says whether a restore lasts and which apps it
still waits for ([../platform/ipc.md](../platform/ipc.md)), so a client that
starts an app of its own knows whether a window of it is expected:

| While | `restore` |
|---|---|
| A restore lasts | `{"active": true, "waiting": [<app key>, …]}`: the key of each saved app that has a place no window has taken yet, the desktop entry's id its app id names, else the app id |
| None lasts, or the login brought nothing back | `{"active": false}` |

A `restore` event goes out as the state changes: when the restore starts,
when the last place of an app is taken, and when it ends.

### The protocol

An app that speaks xdg-session-management-v1 asks for a session with
`get_session`, with the session id it kept or none, and names each of its
windows in it, with `add_toplevel` for a new window and `restore_toplevel`
for one it wants back. The compositor answers as the protocol says:

| The app asks | The compositor |
|---|---|
| A session with no id, or an id it does not know | Makes one under an id that cannot be guessed and sends `created` with it; the app keeps the id for its next launch |
| A session with a known id | Sends `restored` |
| A session another client has in use | The newer client takes it and the older one's session is sent `replaced`: it and its windows are inert from then on |
| A session it has in use itself, a name or session id that is not UTF-8 text of a usable length, a name already in the session, a window already added | The protocol's own errors: `in_use`, `invalid_session_id`, `invalid_name`, `name_in_use`, `already_added`; a reason that is none is `invalid_reason` |
| `restore_toplevel` after the window's first commit | The `already_mapped` error |
| `remove`, `remove_toplevel` | The session, or the window's name, is forgotten and the file written without it |

What a name holds is its window's own state as a saved window has it (its box,
mode, minimized, and its slice and desktop by number), kept current while the
window is open and written again when it closes or the session ends; the
title and the focus are not kept. A window that closes leaves its last state
under the name for the next launch. At most 64 sessions are kept, the least
recently used dropped first,
and in each at most 32 names, the least recently set dropped first; an id or a
name is at most 512 bytes (constants in `src/core/config.h`).

A window that asked for its state back with a name that is known is sent the
toplevel session's `restored` before its first configure, and is placed by
where it is:

| Where | The window |
|---|---|
| During a restore at login, its app has a place waiting whose state is the name's | Takes that place whole: its canvas box, mode, minimized, slice, and its place in the stacking order and the focus |
| During a restore, no such place waits; or outside a restore (an ordinary launch) | Gets the size and state its name holds, maximized, fullscreen or minimized, and opens where a new window opens, where the user is looking: a canvas place from another session would put it out of sight |

A run that does not own the session files (a nested or headless one) keeps the
sessions in memory for its own life alone.

### When it is saved

| Moment | Saved |
|---|---|
| While the session runs | After each change of the desktops, the windows or a screen's view (once its camera comes to rest), at most once every few seconds (a constant in `src/core/config.h`) |
| While a restore lasts | The changes are not written: the file stays as the login found it, so a window that has not come back is not lost from it, and the first write after the restore ends takes the restored canvas. An ending, a log out or a shutdown, takes no snapshot either: it freezes the state and writes only its switch into that file, and Save now answers that the session is being restored |
| Log out, the quit chord's asking path, `quit` | Before any window is asked to close ([../platform/ipc.md](../platform/ipc.md)) |
| A shutdown or restart from anywhere: the power panel, `systemctl`, the power button | On logind's `PrepareForShutdown(true)`: the state is saved and frozen, and logind is let go on as soon as the file is written. The compositor holds a delay lock for the shutdown from the start of the login, so the save is made while every client is still alive |
| A shutdown called off (`PrepareForShutdown(false)`) | Nothing at once: the compositor takes the delay lock again and the freeze lifts, so the state is kept current again, the changes made since the shutdown began included |
| A log out whose windows stay open until the hint over them lapses | Nothing at once: the session runs on, the freeze lifts and the state is kept current again, the switch the log out gave dropped from the file with the first write |
| SIGTERM or SIGINT to the compositor | Nothing new: the state freezes as the last write left it, because a system stopping the session signals the clients with the compositor, and a snapshot taken then would record windows already gone |
| Save now | The saved session alone |

### Files

| File | Holds |
|---|---|
| `$XDG_STATE_HOME/wayland-canvas/session.json` | The state the last session ended with, kept current while it runs, and the next login's switch when the logout gave one, used once and then dropped (`$XDG_STATE_HOME` is `~/.local/state` when it is unset or not an absolute path) |
| `$XDG_STATE_HOME/wayland-canvas/saved-session.json` | The session saved with Save now |
| `$XDG_STATE_HOME/wayland-canvas/app-sessions.json` | The protocol's sessions: each app's session id, its windows' names and the state kept under each, the least recently used session dropped first once a bound is passed and in each session the least recently set name (constants in `src/core/config.h`) |

Each is written whole and renamed into place, so a crash mid-write leaves the
last good file. The ending's writes (session.json, and app-sessions.json when
a name changed since its last write) and Save now are also synced to the
disk, the file and its directory, before the save is called done; the writes that
keep the state current are not, so a power cut loses only the last few
seconds.

## Error states, corner cases

- **An app that is gone or fails to start**: its places are dropped, and the
  other apps come back.
- **An app that opens fewer windows than it had**: the places left are
  dropped when the restore ends; one that opens more gets the rest as new
  windows.
- **A screen not plugged in**: its view is skipped; the desktops and windows
  it showed stay on the canvas where they were.
- **A file that cannot be read, or lists no desktop**: it is set aside beside
  itself, a log line names it, and nothing is reopened from it.
- **A window that maps after the restore ended**: a new window; one that took
  its place before and maps only now is put back as the others were, a
  fullscreen one on a desktop of its own.
- **An app started by hand while the restore lasts**: its window takes a
  remaining place of its app, as a reopened one would.
- **Two clients asking for one protocol session**: the newer takes it, and
  the older one's session is replaced.
- **A window name the session does not know**: `restore_toplevel` is then
  `add_toplevel`: no `restored`, and the window is placed by the usual rules.
- **A named window with no place waiting**: during a restore or not, it gets
  the size and state its name holds and opens as a new window.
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
