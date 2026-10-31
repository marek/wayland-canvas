# Restore at login

Date: 2026-10-30 10:10 EDT

## Context

A login brings back the work the last session ended with. When this plan is
done:

- Logging in reopens what was open at logout: the desktops with their scale
  and tiling, each screen's view, and the apps, relaunched, each window back
  in its place on the canvas at its size, maximized, fullscreen, minimized or
  in its tiled slice as it was.
- The Session page of the settings window chooses what a login brings back:
  what was open at logout, a session saved on purpose with a Save button, or
  nothing.
- Apps that speak the standard session protocol (xdg-session-management-v1)
  get each window back by the app's own name for it; every other app's
  windows are matched to their places by the app they belong to.

Requirements:

- Standard where a standard exists: xdg-session-management-v1 for windows
  that name themselves, the XDG desktop entries for reopening apps, the
  launcher's own launch path for starting them. No app has to learn anything
  private to wayland-canvas.
- What is saved is the state the session had when it began to end: windows
  closing as the session ends never leave it.
- Only a login saves and restores: a nested or headless run never reopens the
  user's apps inside itself, as it never starts the login's services.
- An app an autostart entry starts is not started a second time.
- A window's place stays its canvas position; its desktop and its board are
  derived from it, as at any other time.
- Every behaviour is proven in the scenarios on scratch state, and on a real
  login.

Settled:

- What a login brings back is tied to the state at logout, with a choice on
  the Session page between that, a saved session and nothing.
- Decided: reopening what was open at logout is the default; the state is
  kept current while the session runs, so a crash or a power cut loses
  little; an app with no desktop entry is not relaunched; reopening nothing
  gives a fresh canvas; no list of apps never reopened in this build; the
  power panel's Log out question carries a switch for the next login.
- This plan is built before
  [2026-10-30-0933-remote-desktops.md](2026-10-30-0933-remote-desktops.md);
  a remote session takes part through a box of that plan.

Out of this plan: what is inside an app (its documents, tabs and terminal
commands, which the app restores itself or not at all), several named saved
sessions, and bringing a session to another machine.

The contract lives in
[workspace/restore-at-login.md](../intents/workspace/restore-at-login.md). It
reaches [shell/settings.md](../intents/shell/settings.md),
[input/config-file.md](../intents/input/config-file.md),
[windows/window-management.md](../intents/windows/window-management.md),
[platform/ipc.md](../intents/platform/ipc.md) and
[platform/protocols.md](../intents/platform/protocols.md), each written with
the code that changes it.

## Design

### What the desktops this follows do

| Desktop | How a login comes back |
|---|---|
| Windows 11 | Settings → Accounts → Sign-in options: "Automatically save my restartable apps and restart them when I sign back in", a switch |
| macOS | The Log Out dialog's "Reopen windows when logging back in", remembered from the last logout |
| KDE Plasma | Session restore: on last logout, when the session was saved by hand, or an empty session; a list of apps never restored |

The Session page takes KDE's three choices, which hold both of the others: a
switch is the first choice against the last, and the macOS checkbox is a
decision below.

### What a saved session holds

| Part | Holds | Comes back |
|---|---|---|
| Desktops | Each frame: its number, scale, tiling switch and board | Before any window maps, so a window lands on the desktop and in the slice it left |
| Views | Each screen's camera, by the output's name | When that screen comes up; a screen not plugged in is skipped |
| Apps | Each app with a window open, as the desktop entry its app id names | Relaunched through the launcher's path: the entry's Exec without file arguments |
| Windows | Canvas box, maximized, fullscreen, minimized, its slice, the stacking order, which one had the focus | Placed as each window maps, by the matching below |

Sticky notes keep themselves in their plugin's storage and need nothing here.

### Matching a window to its place

| Order | Rule |
|---|---|
| 1 | The protocol: an app that asks for a window back by its name in its session gets that window's place exactly |
| 2 | The launch trace: a window whose process, or an ancestor, the restore launched (the trace a launch from the overview already uses) takes its app's next saved place, a title that matches first |
| 3 | The app id: a window of a reopened app that cannot be traced (started over D-Bus, handed to an instance already running) takes a remaining place of its app while the restore lasts |
| 4 | Anything else is a new window, placed by the usual rules |

The restore lasts until every reopened app has its windows back or a time has
passed (a constant in `src/core/config.h`); places left unclaimed are then
dropped. An app that asks for a window back through the protocol on an
ordinary launch, outside a restore, gets its size and state and opens where
the user is looking: a canvas place from another session would put it out of
sight.

### When it is saved

| Moment | Saved |
|---|---|
| While the session runs | After each change, at most once every few seconds (a constant in `src/core/config.h`), so a crash or a power cut brings back the state just before it |
| Log out, the quit chord's asking path, `quit` | Before any window is asked to close |
| A shutdown or restart from anywhere: the power panel, `systemctl`, the power button | On logind's `PrepareForShutdown`, under a delay lock the compositor holds until the file is written |
| Save now on the Session page | The saved session alone, the one the saved choice opens |
| Once the session begins to end | Nothing more: the state is frozen, so windows closing and clients dying as the session ends change nothing |

### The choice on the Session page

```
 Session
 ────────────────────────────────────────────────────────────────
 When I log in   (●) Reopen what was open when I logged out
                 ( ) Open my saved session      [Save now]  09:52
                 ( ) Reopen nothing
 Lock after      ...
```

`restore = logout | saved | off` in `[session]` of `canvas.conf`, a row of the
one settings table, so the parser, the first-run file, `settings.get`'s
fields and the page read it from one place.

The power panel's Log out question, the row that turns into Cancel and Log
out for a few seconds, gains a switch for the next login alone:

```
 Log out?   Reopen these windows next time [●]    [Cancel] [Log out]
```

It starts on when the choice reopens at logout. On, the next login brings
back the state at this logout whatever the choice; off, it brings back the
saved session when that is the choice, and nothing otherwise. The logins
after it follow the choice again. The quit chord has no question to carry a
switch and leaves the choice to decide.

### Files

| File | Holds |
|---|---|
| `$XDG_STATE_HOME/wayland-canvas/session.json` | The state the last session ended with |
| `$XDG_STATE_HOME/wayland-canvas/saved-session.json` | The session saved with Save now |
| `$XDG_STATE_HOME/wayland-canvas/app-sessions.json` | The protocol's sessions: each app's session id, its windows' names and their places, kept across logins up to a bound, the oldest dropped first |

Each is written whole to a temporary file and renamed through `fs::` in
`src/core/fs.h`, so a crash mid-write leaves the last good file.

## Decisions for the user

- [x] The default for `restore` (decided: reopen what was open at logout)
- [x] A switch on the Log out confirmation (decided: yes, in the power panel's inline Log out question, deciding the next login alone; the quit chord has none)
- [x] After a crash or a power cut (decided: the state kept current while the session runs, written after each change at most once every few seconds)
- [x] Apps with no desktop entry (decided: not relaunched; a window of one that opens while the restore lasts still takes its place)
- [x] Desktops and views when nothing is reopened (decided: a fresh canvas, desktop 1 alone, as today)
- [x] A list of apps a login never reopens (decided: not in this build)

## Intents

- [x] `workspace/restore-at-login.md`: what a login brings back, the three choices, what a saved session holds, the matching, when it is saved and frozen, the login's alone, error states; its index row, its reading path and the glossary's terms
- [x] `shell/settings.md` (the Session page's choice and Save now), `input/config-file.md` (`[session] restore`), `platform/ipc.md` (`session.save`, the setting's field), `windows/window-management.md` (the restored window's placement row), `platform/protocols.md` (xdg-session-management-v1 and its Globals row) and `platform/cpp-standards.md` (the `src/restore/` folder), each written with the code that adds it

## The saved state

- [x] The state model in a folder of its own, `src/restore/`, one class per responsibility (the saved session and its JSON, the store and its files, the snapshot of the live canvas): desktops, views, apps and windows as one JSON document, written whole and renamed; read back with every field checked, a file that fails set aside beside itself and the login starting fresh
- [x] Saving at every ending the compositor runs (log out, the quit chord's asking path, `quit`) before any window is asked to close, and frozen from then on
- [x] logind's `PrepareForShutdown` under a delay inhibitor lock, so a restart or power off from the power panel or anywhere else saves before the session stops; the lock released as soon as the file is written
- [x] Kept current while the session runs: a write after a change, no more often than a constant allows, never once the session is ending
- [x] Only a login: a nested or headless run neither reads nor writes the files; an option lets a scenario's run own scratch ones
- [x] Save now: `session.save` over the control socket writes the saved session, and the settings report the time of the last save

## Coming back

- [x] Desktops and views restored before the first window maps; a screen that is not there is skipped and its desktops stay on the canvas; the start-up rule for desktop 1 applies when nothing comes back
- [x] Relaunching: each app through the launcher's launch path, its entry's Exec without file arguments and `Terminal=true` honoured; an app an autostart entry starts is skipped; an app with no entry is not relaunched, and a failed start drops that app's places
- [x] The desktop entry an app id names, by one rule: the compositor's, handed to the app bar in the window list so the two never disagree
- [x] Matching windows to places: the launch trace, the app id, a matching title first, each place taken once; the restore ending when every app has its windows back or its time has passed (the protocol's matching is the protocol's box below)
- [x] Placing a restored window: its canvas box, maximized and fullscreen by their own rules (fullscreen on a desktop of its own), minimized onto the shelf, its slice on a tiled desktop's board, the stacking order, and the focus on the window that had it
- [x] X11 apps matched and placed by the same rules, their app id from the X window's class

## The protocol

- [x] xdg-session-management-v1: the global; sessions and window names kept across logins in `app-sessions.json` up to a bound; `restore_toplevel` placing the window before its first commit; `created`, `restored` and `replaced`; `remove` and `remove_toplevel` forgetting what they name
- [x] An ordinary launch that restores through the protocol: its size and state back, opened where the user is looking
- [x] Offered to sandboxed clients; its rows in the protocols and Globals tables

## The setting

- [x] `restore` in `[session]` through the one settings table: the parser, the first-run file, `settings.get`'s fields and `settings.set`
- [x] The Session page: the three choices, and Save now with the time of the last save
- [x] The next login's switch: `logout` carries the power panel's answer, kept with the saved state; the next login follows it once, then the choice again
- [x] The power panel's Log out question with its "Reopen these windows next time" switch, on when the choice reopens at logout; `shell/bar.md`'s power row says so
- [x] The guide: the session page and the configuration page

## Verification

- [x] Unit: the state file's round trip and a corrupt one set aside; matching by the protocol, the trace, the app id and titles; the freeze
- [x] Scenario: a run with foot windows on two desktops (one tiled, one maximized, one minimized) logs out; a second run on the same scratch state relaunches foot and puts every window back, proven by the window list and the screenshot (proven in two halves: savedstate writes the file at logout, the restorewindows variants bring a written one back)
- [x] Scenario: a test client asking for its window back through the protocol lands at its saved box; a second client taking its session over makes the first one's `replaced`
- [x] Scenario: windows closing while the session ends stay in the saved state
- [x] Scenario: the logind stand-in's `PrepareForShutdown` saves the state before its delay lock is released
- [x] Scenario: Save now and the saved choice bring the saved session back; `off` reopens nothing
- [x] Scenario: two outputs get their views back by name; with one unplugged, its view is skipped and its desktops stay
- [x] Scenario: a headless run without the option leaves the files untouched
- [x] Scenario: a restored fullscreen window whose first buffer comes only after the restore's wait has lapsed still gets its desktop
- [ ] On a real login: log out with apps open on several desktops, log back in, everything where it was, at 2x; and a nested run leaving the state files untouched (the user)
- [x] Warning-free build, every suite green, `tools/check.sh` clean

## Review findings

The review of the first landing found these; each is fixed with a test that would have caught it.

- [x] A log out that stays stuck and lapses freezes the state for the rest of the session: the lapse resumes keeping it current, and a later ending saves again
- [x] An ending or Save now while a restore lasts writes a partial snapshot: while held, an ending freezes the file as found (only the switch written) and Save now says the session is being restored
- [x] The restore waits out its whole time for places no window can claim (apps with no entry, empty app ids): those stop holding it once the launched apps are back
- [x] A camera that moves and rests schedules no write: views are kept current like windows and desktops
- [x] Apps are relaunched before the session environment is handed over, and autostart reads its own copy of the desktop names: the relaunch waits for the hand-over, and autostart reads config::desktop_names
- [x] The desktop entries are rescanned on the frame path after a directory change: the rescan leaves the window list's path
- [x] A fullscreen window that maps after the restore ended never gets its desktop; a saved file with no desktops empties the canvas; the ending write and Save now are not synced to disk (the sync has no test; the late fullscreen window's scenario is the box above)
- [x] The Log out switch sends `reopen: false` when the settings were never read: it sends nothing then, and the choice decides
- [x] Small ones: the guide's restore row twice, two restore times that must be equal kept as separate literals, the mode names without a size check, the state directory's fallback for a relative path, a comment naming "today's rules"

## Found later

- [x] The Log out switch widened the power panel to 310 px, but the bar scenarios kept a second copy of its width at 260, so bar-shared read an empty card: one width, the one it is drawn at
- [x] The restore works out each saved window's key once rather than once per place, and ends at once when its timer cannot be made
- [x] The bar scenarios check each opened card's width against the card as drawn, so no copy of a width can agree with a wrong one; a panel's layer surface spans its output, so the widths themselves stay in `world.h`
- [x] Each app was relaunched exactly once regardless of how many windows it
  had saved, so several real processes under one app id (several terminals)
  lost all but one on restore; a saved window now carries which of its app's
  own processes made it, and the restore relaunches once per distinct
  process, proven by a unit test on the grouping and a saved-state scenario
  checking that two real processes come back as two
