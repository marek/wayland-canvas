# Scenario tests

Each scenario runs the **real compositor in-process** on the wlroots headless
backend (`harness::run` calls `Server::init` and `Server::start`), spawns real
`foot` clients, drives input, and takes `grim` screenshots. Every check prints
a PASS/FAIL line; the scenario exits non-zero if any check failed, or if the
compositor stopped before the run reached its last step (a lost backend, its
own shutdown). Scenarios run side by side, each on its own display, control
socket, scratch folder and buses (180 s timeout each). The bar scenario is a
test per phase (`bar-walk`, `bar-notes`, ...; `meson test -C build --suite
bar` runs them all, 300 s each), so a change runs only the phases that
cover it.

## The harness

What every scenario shares lives in `tests/harness/`, a static library the
scenarios link (`harness_lib` in meson.build). A scenario is a table of named
steps run by `harness::run`; `steps.h` documents the driver once - the
results a step returns (`after`, `again`, `go_to`, `finish`), the per-wait
budgets of `wait_for` and `act_when` - and `run.h` the life of a run.

| Header | Holds |
|---|---|
| `steps.h` | the step driver and its waits |
| `run.h` | `begin`, `run`, the compositor under test, `settled()` |
| `check.h` | `check` and `check_near`, a failure printing where it was called |
| `files.h` | scratch directories under `$CANVAS_TMP`, small file helpers |
| `image.h` | `shot` (grim) and PNG reading |
| `devices.h` | the fake keyboard, pointer, touchscreen and tablet |
| `control.h` | the control socket's raw clients and the real `msg` client, run in forked children or through the compositor's spawn |
| `child.h` | child processes: pipe for stdout, SIGTERM first, killed with the run |
| `bus.h` | the private system and session D-Bus |
| `layout.h` | `deco_point`, `bar_mid_y` and the other asks of the layout |

Three things every run does for the one debugging it:

- **One step by name.** `CANVAS_STEPS=<name>[,<name>...]` runs only the
  named steps of a scenario (a step's name as its table gives it, spaces
  and all), in the table's order, after the table's *setup* steps - the
  ones marked `true` as the third field, which start the devices, the
  clients and the windows. Run alone, a step may assume only what the setup
  steps leave; one that needs what an earlier step did names that step
  as well. A name that is no step of the table stops the run before it
  starts. `CANVAS_STEPS="no desktop that way" meson test -C build gestures`.
- **The first failure's screen.** The first failed check saves a grim picture
  of the screen as it was then, `first-failure.png` in the run's scratch
  folder, and prints its path on stderr.
- **Waits for the screen and for a client.** A check that reads a screenshot
  waits for what it expects with `shot_until` (it shoots again at each poll),
  a check of what a client said with `wait_for`; a fixed `after(N)` is only
  for what is deliberate: a backlog left to build, or a check that
  something did not happen.

## What each scenario proves

- **`keyboard.cpp`** — canvas.conf's `[input]` keyboard names reaching a real
  client: foot typing into `cat` reads S, D, F as `sdf` by default and `oeu`
  once the file sets the dvorak variant, live; a layout xkbcommon cannot
  compile is an error of its own line, hinted, with the keymap unchanged;
  `settings.set` takes text values and the repeat settings over the real
  `msg` client, `settings.get` reports them, every keyboard holds the
  two-layout keymap and the repeat, and the Menu key (`grp:menu_toggle`)
  switches the same keys to `ыва`.
- **`gestures.cpp`** — touchpad gesture semantics through the `Gestures`
  entry points (the same ones the libinput listeners call): mapping three
  foot windows, title-bar button hit-testing, maximize, a 3-finger swipe in
  the normal view toward no desktop staying put with a hint (one short of
  the hop threshold moving nothing), pinning the free area beside it as a
  desktop, moving a window between desktops, 4-finger overview open/exit, 3-finger hops
  (including onto a free spot), 3-finger spread tiling (on: the windows
  take the board's halves; off: they keep the board's positions and
  are told they are not; back on: a pinch-in combine then joins the
  incoming window by halving the left half),
  overview desktop create/abandon, minimize/restore via the shelf, a click
  of the fake pointer on the open overview's empty canvas landing on that
  spot, and Super+Ctrl+Right on the fake keyboard jumping to the desktop
  to the right. A gesture forwarded to a client is read from what
  `tests/clients/gesture-client.c` reports, a corner square on the overlay
  layer that binds `zwp_pointer_gestures_v1` and prints each swipe and pinch
  it receives while the fake pointer is over it. Then a desktop's
  scale: the Super + 2-finger pinch following the fingers and settling on 5 %
  steps, clicks and typing through the camera at 80 %, settles that never
  re-place a boarded window or tell a client a scale, twelve settles
  between 50 % and 200 % that change no floating, maximized or tiled
  window, the frame back where it began at 100 %, Super+0 and `0` in
  the overview returning to 100 %, a board laid out at 50 % whose
  membership holds at 200 % although the frame's edges have passed its
  windows' centres, and a window opened at 200 % joining the board
  there by halving the right half, every other window keeping its box. Then,
  views at any zoom: a desktop down at 25 %, where a 2-finger scroll over
  empty canvas moves nothing without Super and with Super held looks away
  even over a window, and a plain 2-finger pinch and a 3-finger swipe
  toward no desktop leave the zoom alone and the view interactive, the
  overview opens further out and returns to the free view at its zoom,
  and Super+0 brings a free view to 100 %. Last, normal-view hops along a
  row of three desktops (the middle one at 80 %): two quick swipes walking
  two desktops, a swipe past the
  last one staying on it with a hint, a long swipe hopping only once, onto
  the 80 % desktop at its scale, a 3-finger pinch with travel hopping like
  a swipe, and from a free view below the row a swipe toward nothing
  staying and one toward the row landing on it. Then launches from the
  overview: an app opening in the overview's target, a free spot; one that
  takes a second to appear, with the overview closed by Escape before it
  does, still opening in the spot it was launched for, unfocused, with a
  hint saying where (traced through the launched shell to its child); a
  window asking to start maximized, far from the canvas origin, filling the
  screen being looked at; and a late launch starting maximized filling the
  free spot it was launched for. The late launches are scratch desktop
  entries in a scratch `$XDG_DATA_HOME`.
  Last, the `[gestures]` options set in-process through
  `server->gestures.set_options`: the four-finger-hops preset (a 4-finger
  swipe hopping in both modes, a 3-finger swipe up opening the overview and
  one down going in, a 3-finger sideways swipe abandoning a desktop, a
  4-finger pinch previewing tile and combine), `off` (3- and 4-finger swipes
  forwarded to the client in the normal view with the camera and the overview
  state untouched; nothing at all in the overview, a pinch included),
  pinch-scale off (a Super + 2-finger pinch scaling no desktop: forwarded in
  the normal view, zooming the overview camera in the overview), the help
  line naming each preset's gestures by its text (keys only under `off`),
  and the defaults restored at the end, a 3-finger hop working again;
  hop-swipe away turning that hop round.
  Then the look away from the 80 % desktop: Super+Alt+Up and a drag over
  the empty canvas above it — moving nothing without Super, with it
  panning the content along with the pointer at the desktop's zoom — undone
  together by double Super, which eases back onto the desktop at its
  scale; Super+Alt+Right looked back from the same way; a hop after a look
  away making its landing the view kept, so double Super stays there; and
  the overview doing the same, even when Escape brings back the very view
  the look away had reached. Last, Super+2..5 from desktop 1 alone making
  desktops above, right of, below and left of it, and a covered slot
  passed over; a desktop scaled while it is the overview's target
  drawing its ordinary tab's label from its own text afterwards, never
  the target's older one stretched; and each direction switch turning its
  own gesture alone: with hops away four fingers up still open the
  overview, with the overview swipe down four fingers up go back in and
  down open it, and the pan switch alone turning Super + a scroll round.
  Then frames allocating nothing: a window drag, the same drag with an IPC
  client subscribed (the window list, compared rather than serialised, and
  told when the focus changes it), and a 3-finger pinch over a desktop of the
  overview with a minimized window on the shelf each run a hundred frames
  after a warm-up while a malloc shim (`alloc-counter.c`, not built into
  sanitizer runs, which own malloc) counts what C++ and the text and JSON
  libraries allocate; wlroots', libwayland's and the GL driver's own frame
  bookkeeping is the renderer's and not counted. A probe first proves the
  counter counts an `operator new` and a `g_strdup`. Last, nine windows wider
  than a third of the screen opening one after another cascade to the right
  edge of the usable area, none passes it, and the next opens on the first
  spot again. Last, a second output at scale 2 beside the first, both in
  the overview with a hint: 100 unchanged frames on both rebuild no text
  texture (a counter in the text cache), and a changed hint builds one per
  scale.
- **`input.cpp`** — device-level input through fake `wlr_keyboard`/`wlr_pointer`
  devices announced on `backend->events.new_input` (the same path libinput
  takes): title-bar drags, double-click maximize, restore/minimize/close
  buttons (incl. hover highlighting), anchored corner resize, Super+Return
  terminal launch, Super+Tab overview + Escape, desktop pin/jump chords,
  swipe events delivered by a device (a 3-finger hop onto the desktop on the
  right, a 4-finger overview), right-click desktop creation, tab-drag
  combining, frame-vs-window drag, and clicking empty canvas to land on a
  free area — then the per-desktop tiling switch end to end: the tab's Tile
  button and `t` toggling it, the two standing windows taking the board's
  halves, Super+arrows stepping a window's slice through the halves and
  quarters by both key orders, a covered window pushed into the free space,
  a join with no free slice left halving a held one, a close freeing its
  slice for the next taker, a drag onto another slice swapping them,
  maximize and minimize keeping the slice reserved or remembered with no
  re-layout, restore retaking it, a hop away and Super+Ctrl+Shift+arrow
  moving the window out to a floating view, Super+Up maximizing there,
  Super+T pinning that view as a desktop the standing window joins, travel
  back to the first desktop with every slice kept, and combining a tiled
  desktop into an untiled one keeping positions and telling the windows.
  Last, the overview's right clicks: on the empty canvas a new desktop, inside
  a desktop clear of windows and on its tab removing it (its windows staying
  put, on no desktop), on a window nothing. Last, canvas.conf, in the run's
  own scratch `$XDG_CONFIG_HOME` (never the user's): written with every
  default on the first run, Super+Space opening the launcher where a lone
  Super tap runs nothing by default, a hand edit saved over the file
  applying to the running session without a restart (`launcher = Super+K`),
  `settings.set` rewriting one line of a hand-written file with every other
  byte kept and reporting the chord taken from the launcher, a `[commands]`
  chord running its command, a bad line listed with its reason and the
  first hinted on every screen, the file's swipe preset reaching the
  gesture engine, the `settings` event reaching a subscriber, and
  `shortcut.capture` over the socket through a forked raw client — the
  recorded chord reported and run by nothing (the terminal it would spawn
  never appears), the same chord unrecorded spawning it, a plain key
  reaching its client, `shortcut.cancel` from a second connection
  answering the pending capture `{"keys": null}` and itself `true` (also
  with no capture under way) after which a bound chord runs its action
  and a plain key reaches the focused client, and the Super tap given to
  the launcher through the socket opening and closing it once the
  double-tap interval has passed, two quick taps running the double tap
  (`pan-back`) and neither single tap, and `shortcut.capture` recording
  two taps as `Super Super` and one, the interval passed, as `Super`.
  Last, a button held on a window keeps the pointer on it while the
  pointer travels off its edge, and the release gives the pointer to what
  is under it.
  Last, the clipboard chords: an X11 client of the scenarios' own
  (`tests/clients/x11-client.c`, through Xwayland) started late and clicked
  to the keyboard, Super+C and Super+V each sending it the app's own chord —
  Ctrl+Insert for the copy, Shift+Insert for the paste — the client saying
  so by X's keycode and modifier state.
- **`launcher.cpp`** — the app launcher: Super+Space opens it — the first
  run having written canvas.conf with every default into the run's own
  scratch `$XDG_CONFIG_HOME` (never the user's), and a lone Super tap
  running nothing by default — the panel renders, search filters, Enter
  and result-click launch foot and close the launcher, the launcher's own
  chord closes the open launcher, logo-as-modifier does not open it,
  Escape and outside-click close it, opening it running no `gsettings`
  program (a stand-in first on PATH records any run; the icon theme is read
  through gio from a keyfile settings backend), no-match queries, and a custom
  desktop entry installed into
  `$XDG_DATA_HOME/applications` before `Server::init`: found by typing its
  name, launched with Enter, and verified by the marker file its spec-quoted
  `Exec` writes plus the foot window it opens. The marker holds the launched
  command's ignored signals and its `XDG_CURRENT_DESKTOP`: SIGPIPE must be as
  the scenario process itself was started (the compositor's own ignore never
  reaches what it launches), and the desktop name `wayland-canvas:wlroots`.
  Last, the launcher's keys, one launch per case: four entries named Quokka
  and two that sort before and after the whole list each log their own word
  into a file when run, so the word says which result the keys selected.
  Down, Up, Tab and Shift+Tab, Ctrl+N and Ctrl+P (and Ctrl+Shift+N, the
  capital), Page Down and Page Up, Home and End (acting on the unfiltered
  list, doing nothing under a query), Backspace, Ctrl+W and Ctrl+Backspace
  deleting a word, Ctrl+U and Ctrl+Shift+U clearing the query, Ctrl+X typing
  nothing, and the keypad Enter launching.

- **`ipc.cpp`** — the control socket's JSON-lines protocol, on the socket the
  compositor exports at `$WAYLAND_CANVAS_SOCKET`, through the real
  `wayland-canvas msg` client, raw clients that write their own lines and a
  layer-shell client (`tests/clients/layer-client.c`, standing for a
  plugin's surface), with a foot window for the title bars to frame.
  `msg state` answers with the theme, the outputs and the desktops, in the
  dark theme and in the light theme inside the overview; its `restore` is
  `{"active": false}` while no restore lasts and its `ending` is false while
  no log out runs, and it lists the foot window by its app id, not
  minimized. Responses come in the order of the requests, each with its id;
  a line that is not JSON is answered with an error whose id is null, an
  object with no method with an error under its readable id, a `params` that
  is not an object with an error naming it, and an unknown method with one
  naming the method, the connection staying open throughout. `msg` exits 1,
  the error on stderr, for a bad theme mode, an output nobody has and params
  that are not JSON, and 2 for no method. `launcher.toggle` and
  `overview.toggle` open and close by the default output and by one named,
  and `theme.set` answers `true` and switches the palette. A `msg subscribe`
  client hears desktops events (a desktop created, moved, combined and
  abandoned, each told), overview events, outputs events (a committed scale
  change, a second output coming and going) and theme events, and runs until
  interrupted; one that stops reading is dropped once over 1 MiB of events
  is unread, and the socket still answers. A line over 64 KiB is answered
  with an error and its connection dropped, the request before it answered;
  a connection ending mid-line gets no answer and is dropped. The
  canvas-surface role refuses `surface.place` with no area, remembers a
  place for a name no surface carries yet, refuses `surface.move` with no
  button held on the surface and `surface.resize` naming an edge there is
  not (no drag begins), and `surface.unplace` forgets the place. The layer
  client's surface lands on the plane at its place and holds the pointer's
  press. Calls a client leaves pending outlive it: a `surface.move` runs on
  until the release, a `capture.pick` leaves the picker up until Escape, a
  `shortcut.capture` ends so that Super+Space opens the launcher again, and
  the socket still answers. A surface of that name mapping again lands on
  the place left for it; once the compositor's own code unplaces the name,
  the next surface maps on no place. Two surfaces of one layer, unanchored
  so that they overlap, show the newer on top in a screenshot, for
  `layer_surface_at` and for the pointer. `window.focus` brings the view
  back to the window and focuses it, centres the view on a window on no
  desktop, and answers an error for an unknown id. `settings.set` compares
  a number with its range before narrowing it, so a value that would wrap
  an int is refused and changes nothing, and one in range is written;
  `settings.get` describes every row of the settings table, the usage of
  `settings.set` names every setting, and each wrong value is refused naming
  its setting, `canvas.conf` unchanged. Last, `msg logout` with the foot
  window open asks it to close and the compositor exits once it is gone, the
  socket file removed.

- **`lock.cpp`** — the lock screen, driven by the scenarios' own locker
  (`tests/clients/lock-client.c`, an ext-session-lock-v1 client built with
  the tests, so no swaylock or hyprlock is needed): the `lock` shortcut
  pushes the locker's action to the shell and locks nothing by itself; the
  locker then takes the session, and the screen is its own fill edge to
  edge while a window capture is refused; a canvas shortcut does nothing,
  the keys and a click reach the locker and the pointer focus is its
  surface, and a three-finger swipe moves no camera; a killed locker leaves
  the session locked behind an opaque fill, the next locker takes it over
  and unlocks it, and the windows come back. Last the idle lock: the
  countdown runs from `canvas.conf`'s default, the timeout asks the shell
  to lock, an idle inhibitor stands the countdown down while it lives and
  it runs again once the inhibitor is gone. Nothing in it touches the
  machine's logind session.

- **`outputs.cpp`** — the screens. With `screen-off-idle` brought forward
  the way the lock scenario brings its timeout forward, every output goes
  off after idle and comes back at a key with its mode, a grim of a dark
  output ends with no file, a locked session idles sooner, and an idle
  inhibitor holds them on. The output-power client
  (`tests/clients/output-power-client.c`, the way wlopm works) turns
  outputs off and on beside the idle policy: input ends only the idle
  reason. A second headless output gets a desktop at its layout box, and the
  lid's panel leaves the layout and returns. The output-management client
  (`tests/clients/output-config-client.c`, the way wlr-randr works) is told
  the outputs and applies scale, position, disabling, enabling and a custom
  mode, answers a test and a configuration that would leave no screen. A
  screenshot is encoded off the loop: a shot taken mid-animation leaves one
  valid PNG and the loop running.

- **`lid.cpp`** — the lid over logind's interface. A stand-in logind
  (`tests/clients/logind-standin.c`, sd-bus) owns `org.freedesktop.login1`
  on the private system bus and the compositor is told to watch it
  (`Options::watch_logind`). The lid closed at start is read from the
  Manager's property; with the panel the only screen nothing is parked; a
  screen plugged in parks the panel, and `PropertiesChanged` brings it back
  where it was and parks it again. The stand-in answers the sleep-delay
  `Inhibit` late, which shows the compositor does not wait for it.

- **`shutdown.cpp`** — the session's state at a shutdown, over the same
  stand-in logind, with the compositor owning scratch session files
  (`Options::own_session_files`). The compositor holds a shutdown delay lock
  from the start; the stand-in's `PrepareForShutdown(true)` writes
  `session.json` with the open window, and the stand-in sees the lock's
  descriptor closed only after the file is there. A window opened after is
  not in the file, which stays as it was. `PrepareForShutdown(false)` makes
  the compositor take the lock again and keep the state current again, the
  window opened meanwhile included.

- **`quitstuck.cpp`** — a quit that a window holds up: two foot windows, one
  stopped (SIGSTOP) so that it never answers a close, and the compositor
  owning scratch session files (`Options::own_session_files`). The control
  socket's `state` says `ending` is false before any window is asked to
  close. `msg logout` with `reopen` set answers `true`: the window that
  answers closes, the stopped one stays and the session runs on, a hint
  counts it ("1 window is still open. Log out again to quit now."), and
  `session.json` holds both windows and the switch, as the ask found them.
  `state` says the session is `ending` while the windows left open are
  counted. When the hint lapses it is gone, `ending` is false again, and
  `session.json` is kept current: it holds only the window still open and
  the switch is gone from it. Super+Shift+E then hints "Press Super+Shift+E
  again to quit"; the second press asks every window to close, the stopped
  one stays with a hint counting it ("1 window is still open. Press
  Super+Shift+E again to quit now."), `state` says `ending` for that ask,
  and a further press quits at once with the window still open.

- **`moves.cpp`** — carrying a window to another desktop or screen: a
  maximized window moved to a desktop of another scale restores there at its
  own size, `move-to-desktop-N` makes a missing desktop beside Desktop 1 and
  the view follows, a fullscreen window on a desktop of its own is not
  moved, and the screen moves land at the same share of the other screen's
  view, keep the cameras and the focus, and carry maximized and tiled
  windows through the same verb.

- **`boards.cpp`** — a crowded desktop, with `tests/clients/windows-client.c`
  (many small xdg toplevels from one process): seventy windows are all tiled
  by a board and all carried by a combine, the minimized ones too, and a
  minimized window combined into a tiled desktop joins its board when it is
  restored.

- **`controls.cpp`** — the controls the guide lists that no other scenario
  drives, with the same windows client: Super + the left button moving a
  window from its body and Super + the right button resizing it, Super+Q
  and Alt+F4 closing the focused window, Super+W toggling the overview; in
  the overview the arrows hopping the target, Delete and BackSpace
  abandoning, N making a desktop, M combining, + and - zooming, the tab's
  abandon button, a 4-finger swipe up zooming further out, a plain 2-finger
  pinch zooming and a 2-finger scroll panning.

- **`dragdrop.cpp`** — a drag and drop between two clients, the scenarios' own
  (`tests/clients/drag-source-client.c` starts a drag with the serial of
  the press it was sent, `tests/clients/drop-target-client.c` takes the drop
  and writes down what it received): the offer reaches the window under the
  pointer and follows it in the window's own coordinates, the target accepts
  `text/plain`, the text crosses on the drop and the source is told the drop
  was performed and finished; a drop on empty canvas cancels the drag, and a
  drag started with a serial the compositor never issued is cancelled with no
  window offered it. A session that locks with a drag in hand (the locker is
  the scenarios' own, `tests/clients/lock-client.c`) leaves it to its drop:
  the drag survives the lock and its source is not told it was cancelled, no
  key reaches the locker while the button is held, and the release ends the
  drag, its source told it was cancelled, and gives the keyboard to the
  locker's surface, whose keys then reach it until the locker, told to
  unlock, unlocks the session.

- **`twoscreens.cpp`** — two outputs side by side. Scales 1 and 2, with an xdg
  popup opening across them (`tests/clients/popup-client.c`: a window and a
  popup that SIGUSR1 opens and closes, reporting what it is told): the popup
  is placed where its positioner says, told it is on both outputs and the
  sharper scale, and drawn on both in a screenshot of the layout. Then an
  output unplugged while a gesture is forwarded to a client on it
  (`tests/clients/gesture-client.c` on the output that goes): a pinch, a
  swipe and a hold each end for that client once, cancelled, and none of the
  rest of the gesture reaches it or changes the output left.

- **`remotewindow.cpp`** — the remote session's Wayland library
  (`src/remote/wayland/`) on an output of scale 2, through
  `tests/clients/remote-window-client.cpp`, which draws a known picture
  (`tests/clients/remote-pattern.h`) and prints every event it is told. A
  `remote_drawn` window at scale 2 is drawn one to one, a repainted rectangle
  changes and nothing around it does, and it has no title bar; fake devices
  give it pointer motion, buttons, wheel notches and touchpad travel (arriving
  as steps of a constant distance) and keys (arriving as keysyms, with the
  modifiers and the keyboard's own xkb state), and its popup opens where it
  was asked, under the grab of the press that opened it, takes the pointer,
  and is dismissed by a press on another client's window, which that same
  press raises and gives the keyboard as the grab ends, without sending the
  window's client a click. A keyboard move made while a popup holds its grab
  lands when its client closes the popup. The popup's grab ends too, its
  client told it is done and the compositor holding no popup, when the
  session locks (the locker is the scenarios' own,
  `tests/clients/lock-client.c`: the keyboard is its, the keys typed and a
  click reach it and no key reaches the popup's client), when a layer
  surface holding the keyboard exclusively maps (`tests/clients/seat-client.c`,
  as a password dialog does: it has the keyboard and a key typed reaches it,
  not the popup's client), and on a press the compositor keeps: a title bar,
  whose window is focused and has the keyboard, the empty canvas, which
  leaves the keyboard with the focused window, and a finger's tap on it. The
  clipboard is both ways between three instances of the client. A `screen`
  window has the compositor's title bar and, fullscreen, is drawn scaled to
  the output with its shape kept between black bars.

- **`remotescreen.cpp`** — the session program (`wayland-canvas-remote
  connect`) against the real compositor and the stand-ins of
  `remote-standins/`: the stand-in Mac (`mac.py`, an RFB server that draws a
  screen from a world file and logs the input it gets; `bin/ssh` first on PATH
  behind a wrapper that writes down each command line) and, on private buses,
  a stand-in Secret Service (`secret_service.py`, the accounts' passwords) and
  notification server (`notifications.py`). The Mac's screen as one window
  opens fullscreen on a desktop of its own that the output shows, a foot
  window left on the first, with the app id `wayland-canvas-remote.mac-mini`,
  the account's name as its title and the keyboard; a screenshot shows the
  Mac's windows and backdrop scaled by 1.44 between two black bars of 64 px,
  none of it cut off. Clicks and keys reach the Mac's log at the Mac pixel
  under the pointer and as keysyms (`a`; `A` inside Shift_L; Super+V as Alt_L
  held over `v`; no Control); a selection made here is on the Mac's
  pasteboard, and one changed on the Mac moves nothing here until its cut text
  arrives, after which a paste reads the Mac's text; the pointer is the Mac's
  arrow, a wheel step is button mask 16 down and 8 up, and 45 px of touchpad
  travel are three steps down. SIGTERM ends the session as `Disconnected` with
  no notification and its desktop gone; the wrapper's log shows one ssh master
  and one tunnel to port 5900. A second account at scale 2 is drawn at buffer
  scale 2, and closing its window ends it as `The window was closed`. With
  `failures` (`remotescreen-failures`) nine sessions each end for their own
  cause: a refused login, an address nothing answers (`mac.py` stopped),
  Remote Login refused, Remote Login refused by the Banner Mac, whose ssh
  ends on a hostile last line (an escape sequence, two bytes that are not
  UTF-8 and 10 000 bytes of text), a password the keyring lacks, `127.0.0.1`
  and `localhost` as the address, a connection the Mac drops, and the
  compositor closing the session's connection. Each leaves `ended` and its
  sentence in the state file, no process and no ssh control socket, and one
  notification with that sentence; the Banner Mac's sentence carries the
  last line without its escape sequence, with the bad bytes replaced and cut
  at 200 bytes.

- **`remotecheck.cpp`** — `wayland-canvas-remote check` on one account at a
  time, against the stand-in Mac (`mac.py`, `bin/ssh` behind a wrapper that
  logs each command line), a stand-in Secret Service (`secret_service.py`)
  and the connect-redirect shim (`connect_redirect.c`, preloaded into the
  check), which sends a connect to the documentation address 192.0.2.10 to a
  stand-in's port: 22 to a socket the scenario only listens on, 5900 to
  `mac.py`, to a socket nothing reads or to a closed port. Each case asserts
  the JSON lines the check printed, in order (address, login, Remote Login,
  window list, titles and raise, each with its label, detail and fix), the
  exit status, the ssh masters and tunnels the wrapper saw, the raises `mac.py`
  logged, and that no process of the check and no ssh control socket is left.
  An account through Remote Login and one that connects directly (the address
  answering on 5900, no tunnel) pass every part. Then each way a part fails: a
  wrong password, the later parts still passing; Remote Login refused, with
  and without a direct connection, the parts that need it `Not checked`; no
  Screen Sharing behind an ssh account; nothing answering on port 22 or, for a
  direct account, on 5900, the check stopping at the address; a locked Mac; no
  window titles; Accessibility not granted; `127.0.0.1` as the address; no
  password in the keyring; a Windows account. A check sent SIGTERM while it
  waits on a Screen Sharing that never answers has printed the address and
  exits 1.

- **`remotewindows.cpp`** — the Mac's windows one by one: the session program
  against the real compositor, the stand-in Mac (`mac.py`, whose world lists
  Finder's Documents, Notes' Todo, a Dock and the menu bar; `bin/ssh` behind a
  wrapper that logs each command line and answers the window list), a
  stand-in Secret Service (`secret_service.py`) and notification server
  (`notifications.py`) on private buses, and the connect-redirect shim
  (`connect_redirect.c`, preloaded into the session), which sends the
  documentation address's port 5900 to `mac.py` for an account that connects
  directly. With no variant, Documents, Todo and the menu bar (800 x 24) are
  windows with app ids `wayland-canvas-remote.studio.<bundle id>`, with no
  title bar of the compositor's, and the Dock and the screen are none; a
  screenshot shows each as `mac.py` draws it, and each app's window lists an
  icon file in `msg state` that holds its app's colour. A Photo opening in
  front of Todo opens here; Todo recoloured on the Mac changes where nothing
  covers it and keeps its last colour under the Photo; a window closed,
  retitled or resized on the Mac is closed here, the same window retitled, or
  resized and drawn whole. A Mac that locks shows its screen as one fullscreen
  window and none of its windows, which return when it unlocks, and a second
  output draws the same windows with the Mac's pixels. SIGTERM ends the
  session as `Disconnected`. With `scale2` (`remotewindows-scale2`) the output
  and the Mac are of scale 2: windows are drawn one to one (300 x 200 pt is
  600 x 400 px) and the pointer over one is the Mac's arrow. With `input`
  (`remotewindows-input`) a window the Mac's list leaves out (a Dock's) leads
  the list over the Photo, and a click on the Photo, the first window kept,
  logs no raise; a click on the part of Todo the Photo covers logs one raise
  of Todo before its press and release, a click on the window in front raises
  nothing, a click on the Photo puts it over Todo again, and a wheel step
  over the covered part logs one raise of Todo before it reaches the Mac at
  the pixel under the pointer; keys for Documents, behind the others, arrive
  as keysyms (Alt+C as Alt_L over `c`, Ctrl+C as Control_L over `c`) after
  one raise of Documents. Closing the Photo twice at once, with Control, `b`
  and the left button held on it, asks the Mac to close it once and notifies
  nothing; the Mac sees `b`, Control and the button let go after the close,
  and Control, still held, pressed again as the keyboard returns to
  Documents. The menu bar's close asks the Mac nothing. Two untitled windows
  of one app (Terminal's 131 and 132) are told apart by the Mac's window id:
  sizing the second asks the Mac for window 132 alone, and closing it, then
  the first, closes each in turn. Sizing Todo asks the Mac once, and a fixed
  window the Mac refuses goes back to its size and is not asked again when
  the focus moves; a Super+right-drag, at once and at a hand's pace, ends on
  the last size the Mac was asked for. With Accessibility revoked a refused
  close leaves the window and notifies, the notification's `>` and `&`
  escaped as markup, and a click on a window behind logs one refused raise
  and its press never reaches the Mac. Text copied in another window reaches
  the Mac's pasteboard, its owner asked for it, once a Mac window has the
  keyboard, and the Mac's text is the selection here once the keyboard
  leaves its windows; wheel steps (masks 16 and 8) and touchpad travel
  (20 px one step down with 5 left over, 40 more three, 30 back two up)
  reach the Mac pixel under the pointer, and on a second output a click and
  a wheel step reach the same pixel with the Mac's arrow drawn there. Then
  the Private Mac, an account that does not share the clipboard: the
  keyboard entering its window while another client owns the selection
  never asks that owner for its text, and a key and the left button held
  there as SIGTERM ends the session are down on the Mac, then let go on it
  before the connection closes, the session ending as `Disconnected`. With
  `fallbacks` (`remotewindows-fallbacks`) five accounts show the screen as
  one fullscreen window, the session connected and the state file saying
  why: a window list line the parser refuses; the window-list script ended
  by SIGTERM after the windows opened, its ssh ending on a hostile last line
  (an escape sequence, two bytes that are not UTF-8 and 10 000 bytes of
  text), which the state file carries without the escape sequence, with the
  bad bytes replaced and the cause cut at 1024 bytes; a list with windows
  and no display; a list whose main display is half the picture (two
  displays side by side); and, for the account that connects directly,
  Remote Login refused. Each ends as `Disconnected`, no notification.

- **`remotepopups.cpp`** — the Mac's menus and tooltips as xdg popups of
  their windows (`remotewindows-popups`): the session program in one-by-one
  mode, the stand-in Mac (`mac.py`, whose world gains and loses windows at the
  menu and tooltip layers; `bin/ssh` first on PATH), a stand-in Secret Service
  (`secret_service.py`) and notification server (`notifications.py`), the
  connect-redirect shim (`connect_redirect.c`, preloaded into the session) and
  the remote-window client (`tests/clients/remote-window-client.cpp`) as a
  second client. A tooltip is a popup of its app's window at the exact place
  the Mac put it, with no grab on the seat, drawn there, and gone when the Mac
  stops listing it. After a click on a window, which reaches the Mac at its
  pixel, a menu the Mac lists is a popup of that window at its exact place
  under that click's grab; a click on it reaches the Mac at the menu's pixel
  and leaves it open; a submenu is a second popup hanging on the menu, with
  the grab as well, and when the Mac stops listing both they close with the
  grab and the session keeps its windows. A menu ended by a press on the
  second client's window is not opened again while the window list still holds
  it, and is once the Mac has stopped and started listing it. A session that
  ends with a menu and its submenu open (SIGTERM) ends as `Disconnected`,
  with no notification, no process left and no protocol error posted by the
  compositor, its popups closed top down with its windows.

- **`remoteoffscreen.cpp`** — a Mac's windows that leave its screen
  (`remotewindows-offscreen`): the session program in one-by-one mode, the
  stand-in Mac (`mac.py`, whose world marks windows minimized and whose log
  records the `unminimize` and `raise` the session sends; `bin/ssh` first on
  PATH), a stand-in Secret Service (`secret_service.py`) and notification
  server (`notifications.py`), and the connect-redirect shim
  (`connect_redirect.c`, preloaded into the session). Four windows (Finder's
  Documents, Notes' Todo, Preview's Photo and Slides) are windows here, none
  minimized, each with its own picture in its capture. A window the Mac
  minimizes is minimized here, the others not, and keeps its last picture;
  restoring it here logs `unminimize` and then `raise` for it, once each, and
  it is shown and stays shown. A window that goes off the Mac's screen by
  itself and comes back is minimized and then shown again with nothing asked
  of the Mac, unless a local client (a foot window) has the keyboard: then
  the window that came back does not take the keyboard, it stays minimized
  and the client keeps the keyboard, and restoring the window here shows it
  with nothing asked of the Mac. Both of Preview's windows minimized, as
  when the app is hidden, are each minimized here and keep their pictures;
  restoring Photo asks the Mac for Photo alone and Slides stays minimized,
  unasked. With Accessibility revoked, restoring Slides shows it at once
  and, as the Mac's `raise` is refused, minimizes it again with no
  `unminimize` logged; a minimized window the Mac closes closes here and the
  others stay. With Accessibility granted again, a minimized window closed
  here asks the Mac to close it, once, and it does; the window closes, the
  others stay and no refusal is told.

- **`remoterestore.cpp`** — a remote session as part of the restore at login:
  two runs of the real compositor over one scratch state directory, each
  owning its session files, with the stand-in Mac (`mac.py`, `bin/ssh` behind
  a wrapper that logs each command line), a stand-in Secret Service
  (`secret_service.py`) and notification server (`notifications.py`) started
  again on private buses for each run. In the first, with no shell, an
  account's session connects, its screen window leaves fullscreen, is moved to
  100, 80 (not where a new window opens) and goes fullscreen again, and the
  session logs out: `session.json` holds the window by the app id
  `wayland-canvas-remote.mac-mini` and its title, fullscreen, with that box;
  `app-sessions.json` holds it as `screen` in the account's session, with the
  same mode and box; the state file says `The window was closed`, with no
  notification. In the second, a login with the real shell running only
  `canvas.remote` and a probe plugin of the scenario's own, `msg state` says a
  restore is active and waits for the account's window, the probe has been
  told the same, and the plugin connects the account by itself, no click made,
  through one more ssh master. The window returns fullscreen on a desktop of
  its own, filling it, leaving fullscreen goes back to the saved box, a
  `restore` event on `msg subscribe` ends the restore, `msg state` lists it
  with the focus on the desktop it fills, and a screenshot shows the Mac's
  windows scaled to fit. After SIGTERM ends it as `Disconnected`, the shell
  reloads on an edit of shell.json, is told no restore lasts and connects
  nothing: the state file stays `Disconnected`, no ssh runs, no window opens.
  With `off` (`remoterestore-off`) canvas.conf says `restore = off`: `msg
  state` and the probe report no restore, and after four seconds there is no
  state file, no ssh run, no window, no `restore` event and nothing brought
  back. With `windows` (`remoterestore-windows`) the account shows the Mac's
  windows one by one: in the first run two Finder windows, Todo and the menu
  bar are each moved to a box of their own and the session logs out: the
  program says `Disconnected` and the Mac's log holds no close and its state
  no closed window, and `session.json` and `app-sessions.json` hold every
  window by its app id and its name in the account's session
  (`<bundle id>:<Mac window id>`, `menubar`), at its box; in the second the
  restore waits for their app ids, the plugin connects the account, and
  every window lands at its own box by its name, the two Finder windows too
  though they swap titles between the runs, while a window the Mac opened
  since opens as any new window does. In every variant nothing of the run is
  left running.

- **`remotepagelive.cpp`** — the Remote page of the settings window over the
  real session program: the real compositor and shell (running only
  `canvas.settings`, `canvas.remote` and a probe plugin of the scenario's own),
  the stand-in Mac (`mac.py`, `bin/ssh` behind a wrapper that logs each
  command line), a stand-in Secret Service (`secret_service.py`) holding the
  accounts' passwords and a notification server (`notifications.py`) on
  private buses; the accounts' documentation addresses are given only to the
  stand-in ssh, so no connect-redirect shim runs. Every press is a click on
  the settings window (opened with Super+I, then the Remote tab) and every row
  is read off a screenshot. With no variant (`remotepagelive`) the page lists
  the one account with no session and no state file; Connect makes the state
  file say connected, the Mac's screen a window and the row connected in the
  accent colour, through one ssh master and one tunnel, with no notification.
  The shell then reloads on an edit of shell.json: the state file is the same
  session's (same pid, same start), its program and ssh master (same pid)
  still run, no ssh starts again and its window is the same one; the page
  opened again says connected, and Disconnect there ends the session as
  `Disconnected`, program and window gone, no session, ssh or tunnel process
  and no control socket left. With `failures` (`remotepagelive-failures`)
  Connect is clicked on a row whose login the Mac refuses, one whose Remote
  Login refuses and one whose address nothing answers (`mac.py` stopped). Each
  session ends with its sentence in its state file and one notification
  carrying it, with nothing left running, and the row is read as pixels:
  under the account sit a row from a state file written by hand with that
  sentence and one with the sentence's last character changed, all three from
  one name and address, and the failing row is the picture of the first and
  not of the second.

- **`restorecanvas.cpp`** — the desktops and views a login brings back, from
  a session.json written into the run's scratch state before the compositor
  starts (three desktops, one at scale 2 and tiled, and the views of two
  screens by name). Run with two screens (`restorecanvas`: the first up at
  start-up, the second plugged in later, a third with no saved view): the
  desktops are as saved and none is made for a screen with a view, each view is
  where it was saved, and the third starts as a new screen on a desktop of its
  own. With one screen (`restorecanvas-one`): its view is restored, the other's
  is skipped and all three desktops stay. With no file (`restorecanvas-none`):
  Desktop 1 alone at the first screen's initial view. The control socket's
  `state` shows the numbers, frames and views.

- **`restorewindows.cpp`** — the windows a login brings back, from a
  session.json and two desktop entries written into the run's scratch before
  the compositor starts: Desktop 1 and three windows of two apps (the windows
  client under an app id of its own, two windows, and foot, one), one at a
  saved box with the focus, one maximized, one minimized. The apps are
  reopened through their entries, which note the environment they start in:
  the run's XDG_CURRENT_DESKTOP is another desktop's when the compositor
  starts, and every app must have been started with `wayland-canvas:wlroots`
  and the compositor's display. Each window takes its saved place,
  proven on the canvas, by the window list over the control socket and in a
  screenshot; once the restore is over the state is kept current again. With
  `saved` (`restorewindows-saved`): `restore = saved` in canvas.conf brings
  back saved-session.json, not the window session.json holds. With `off`
  (`restorewindows-off`): both files are there and no app is reopened. With
  `places` (`restorewindows-places`): Desktop 2, tiled, whose two windows
  come back seated in their halves; a window saved fullscreen over the others
  of Desktop 1 comes back fullscreen on a desktop of its own while the screen
  keeps looking at Desktop 1; an X11 window (its class the entry's app id,
  from the X11 client) is matched and placed by the same rules; the saved
  stacking order holds across all five and the saved focus is given when the
  restore ends, shown by the window list and by screenshots of both desktops.
  With `late` (`restorewindows-late`, about 70 s: it outlasts the 60 s the
  restore waits for windows): a window saved fullscreen over the window of
  another app, whose client (`tests/clients/windows-client.c`, `--hold-map`)
  sends its first commit at once, so the restore claims it, and its first
  buffer only after the wait has lapsed. The restore ends with the window
  unmapped (the saved focus is given, and no desktop is made), and when the
  window maps it still goes fullscreen on a desktop of its own while the
  screen keeps looking at Desktop 1: seen on the canvas, in the control
  socket's window and desktop lists, and in screenshots of Desktop 1 and of
  the new desktop, which the window fills. With `timer`
  (`restorewindows-timer`) the late window's session is saved and the
  restore's timer cannot be made: the scenario's own
  `wl_event_loop_add_timer` refuses the one the restore asks for, as an
  event loop out of file descriptors would. The restore, having asked for
  its timer and been refused, ends at once and waits for no app, and the
  state is free to be saved, where the restore would have waited for ever.

- **`xwayland.cpp`** — X11 applications, driven by an xcb client of the
  scenarios' own (`tests/clients/x11-client.c`, built with the tests
  because this machine has no xterm or xeyes): the session names an X
  display, no X11 window exists before a client runs, and the client's
  window then maps as a view with its X11 title and the same title bar
  every window gets, where the user is looking. A click and a key reach
  the client, the title bar's maximize button maximizes it (the client is
  told its new size), and the × closes it through `WM_DELETE_WINDOW` —
  the client says so itself and its view goes with it. Then the client's
  own menu — an override-redirect window — which must sit exactly where
  the client put it, wear no title bar and take no focus; the clipboard
  both ways, an X11 client's copy read with `wl-paste` and a `wl-copy`
  read back inside the client; a compositor of its own, headless on its
  own display, whose `WLR_XWAYLAND` names a binary that is not there: it
  starts, serves its display and stops. Then X's own picture following
  the canvas — a window opened over another takes the click, a minimized
  one takes none, windows past X's screen or larger than it at 25 % take
  clicks at their own points, a click straight after a jump lands where
  it was aimed and so does a press in the same instant as the jump, held
  until X has taken in the moves; on a tiled desktop a modal dialog whose
  hints go to X in the one flush that maps it, as toolkits send them,
  floating centred over its window and still floating after Super+T
  switches tiling off and on; a dialog that maps bare and joins the board,
  its parent and modal state arriving afterwards, leaving the board to
  float centred over its window; a modal dialog whose map request finds
  Xwayland stopped (SIGSTOP) leaving the compositor answering `msg state`
  within 100 ms, and floating modal once Xwayland is continued;
  the keyboard following Super+1 and Super+2 to the window last used on
  each desktop; and last fullscreen: Super+F on a window beside another
  taking it to a new desktop of its own, overlapping none, the screen and
  the keyboard with it and the other window left in place, Super+F
  bringing it back and the desktop going, and a window alone on its
  desktop going fullscreen in place.

- **`touch.cpp`** — the touchscreen and the pen, through a fake
  touchscreen and a fake pen tablet announced on the headless backend and
  a touch, pointer and tablet-tool client of the scenarios' own
  (`tests/clients/touch-client.c`, which asks for the compositor's title
  bar and can leave touch or tablet support out). A tap and a drag reach a
  window as touch, the drag still its window's past the window's edge;
  one finger drags a window by its title bar; a finger held still on the
  overview's empty canvas makes a desktop there, as a right click does;
  two fingers on the canvas look away and spread to scale the shown
  desktop; three fingers hop and four open the overview, but with the
  capture picker open (Super+Shift+4) neither does anything, the picker
  staying until Escape closes it, after which the hop works again. A finger on a
  window as the session locks is cancelled for it, and locked, a tap
  reaches only the locker, as a click since it takes no touch. A window
  without touch support gets a tap as a click; the pen reaches a tablet
  client with pressure and tilt, a client without tablet support as the
  pointer with the barrel button as the right one, and drags a title bar.
  Where this machine has Xwayland, a tap and the pen's tip reach an X11
  window as its press, within a pixel (Xwayland passes a touch through its
  device's 0..65535 range and back). Last, a touchscreen naming a second
  output acts on that output.

- **`capture.cpp`** — the shots-and-recordings UI, end to end, with the
  XDG pictures and videos dirs pointing into `tmp/scenarios/capture/`
  and an `xdg-open` stub on PATH (nothing touches the real user dirs or
  opens a real viewer). Every saved shot is compared pixel for pixel
  against grim — the whole screen (Super+Shift+3, Shift+Print, and the
  toolbar's screen mode), a dragged region (Super+Shift+4, the
  toolbar's region mode), a clicked window and a Space-mode window
  (exactly its frame, alone, at the output's scale). Ctrl on a shot
  chord and the toolbar's destination option are read back with
  wl-paste and matched against the same grim reference. The thumbnail:
  pixels appear bottom-right, a swipe dismisses them, a click reaches
  the xdg-open stub with the saved file's path. The picker keys (Space,
  Esc, Print) behave; the timer's shot lands only after its countdown.
  `capture.pick` answers a dragged region by its numbers, a window by
  its session id and ext-foreign-toplevel identifier, an output and the
  portal's `any` both ways, cancels as `cancelled`, and refuses a
  second concurrent pick; the `msg capture.pick` chooser bridge prints
  the chosen stdin line byte-exactly and stays silent on a cancel.
  Recordings are the compositor's own offscreen frames piped into a real
  ffmpeg: whole screen (stopped by Alt+Print), a region and a window, the
  window's rectangle frozen at pick time (both stopped by `capture.stop`),
  each left as a file ffprobe reads at the right size — odd edges cropped
  to the encoder's whole macroblocks — with `capture.recording` events and
  the state's `recording` following start and stop, and `capture.stop` on
  nothing an error. Last, a recording whose encoder never reads: a
  stand-in `ffmpeg` (`recorder-standins/ffmpeg`, put first on PATH for
  that one start) waits for the pipe to close and reports what it was
  given and how much the pipe still held. While it runs IPC `state`
  answers within 500 ms, frames that came due behind it are dropped and
  counted, grim still gets the screen, and `capture.stop` ends the
  recording with the written frames unread.

- **`sharing.cpp`** — the capture core, its protocols and the portal. The
  offscreen captures first: two foot windows mapped (they start overlapped
  at the centre), pulled apart with a title-bar drag, then the offscreen
  whole-output capture and a region capture compared pixel for pixel
  against grim's screenshot and `grim -g` crop of the same areas, and a
  window capture checked to be exactly the frame at the output's scale.
  "Over" is then dropped back over most of "under": the window shot of
  "under" must be pixel-identical to the one taken while nothing covered
  it (what overlaps a window leaves no trace), while the whole-output
  capture changes inside the overlap and nowhere outside the moved
  window's old or new frame. Then the capture protocols: plain `grim` now
  travels ext-image-copy-capture (it prefers the ext managers when they are
  offered) and its whole-output screenshot is compared pixel-exact against
  the offscreen capture, and `grim -T <ext-foreign-toplevel identifier>`
  captures "under" by name, again pixel-exact against the offscreen window
  capture taken while "over" still covers most of it. Last, the portal:
  a private `dbus-run-session` with scratch XDG dirs and its own PipeWire
  (never the machine's bus, portal or config — a machine without the
  portal pieces skips the phase) runs a Python+Gio ScreenCast client that
  must receive a PipeWire stream for a monitor and for a window; xdpw's
  chooser is the compositor's own `wayland-canvas msg capture.pick`
  bridge, and the scenario answers its picker by clicking the source the
  client asked for.

- **`foreign.cpp`** — what a window tells a taskbar, and what a taskbar
  may ask of it. `tests/clients/foreign-client.c` binds
  `zwlr_foreign_toplevel_manager_v1`, prints each handle's title, app id,
  state and output enters and leaves as one line each, and sends the
  requests it reads from a FIFO under the run's scratch. The scenario
  maps a foot window and finds it listed once with its title, app id and
  activated state and on the output; the compositor maximizes and
  unmaximizes it and the taskbar is told each time; the taskbar's
  maximize, unmaximize, minimize, activate, fullscreen, unfullscreen and
  close requests each reach the window (its mode, minimized flag and focus
  read from the compositor, the close from the client's `CLOSED` line) and
  are reported back, a
  title already sent never again; the window moved off every output and
  back is reported leaving and entering; a window whose title changes
  after it opened is published under its new title.

- **`toplevelicon.cpp`** — a window's own icon (xdg-toplevel-icon-v1).
  `tests/clients/icon-client.c` maps one xdg toplevel that gives itself an
  icon by buffers (ARGB8888 or XRGB8888) or by name before its first commit,
  replaces it on SIGUSR1, unsets it on SIGUSR2, unmaps without destroying its
  toplevel on SIGHUP, and prints the sizes the compositor advertised. The
  scenario runs ten of them (four buffers sent as 40, 16, 48 and 28 px, one
  buffer, an XRGB buffer, a name, none, a FIFO's path and a `../` path as
  name, a theme name, one that unmaps) and reads the advertised sizes against
  what the switcher and the app bar draw at one and two times the scale; the
  control socket's window list for each (`icon` an object with the PNG's path,
  an object with the name, or null); the PNG's place under `$XDG_RUNTIME_DIR`,
  its name by the window's id, its size and pixels (the largest buffer, an
  XRGB one made opaque); the switcher's screenshot at each tile's icon (the
  buffer nearest the drawn size, drawn as wide as the switcher's icon times
  the scale, on an output at scale 1 and at scale 2), and again after the icon
  is replaced with the panel open; the replaced file gone, an unset icon's
  file gone, an unmapped window's file gone, a closed window's file gone, and
  after the run the files left and the folder gone. The app bar's side is the
  `appbar` phase of `bar`.

- **`session.cpp`** — the shell plugins a login needs, in a private world:
  its own `dbus-daemon` system and session buses on sockets in
  `<tmp>/sb/` (see `bus.h`), scratch XDG dirs, and a scratch PAM service
  that accepts one known password through `pam_exec`, so the machine's
  notification server, polkit agent, logind session and login stack are
  never reached. The notification server keeps its bus name against a
  second daemon; the lock shortcut locks the session through the locker
  plugin, whose clock moves on to the next minute while locked (a shot
  just past the minute's turn, so the run waits up to a minute), a wrong
  password keeps it locked and the right one unlocks it; the password
  dialog, on the polkit plugin's stand-in flow, stays open on a wrong
  password and tells polkit so.

- **`bar/`** — the top bar's panels, on a private world: before the
  compositor starts, the scenario brings up its own `dbus-daemon` system and
  session buses on sockets in a short folder of the run's own under `<tmp>/`
  (a bar process must
  never touch the machine's buses) and launches
  `tests/scenarios/bar-standins.py` on them, which provides deterministic
  stand-ins — NetworkManager with one Wi-Fi device and five networks
  (`HomeNet` connected and known, `OldCafe` known and forgotten later,
  `CafeGuest` secured-unknown, `CorpNet` enterprise (802.1X), `LibraryFree`
  open),
  BlueZ with a powered adapter plus one paired and one unpaired device,
  UPower with a discharging 55 % battery, power-profiles-daemon, a PipeWire
  daemon of the run's own holding one null sink, and a
  status-notifier tray item with a five-item menu. The weather fetch stays
  in the private world too: a curl stand-in sits first on the PATH the bar
  inherits, answers wttr.in at once from a canned response captured once
  (`tests/scenarios/bar-standins/wttr-j1.json`, three forecast days) and
  passes anything else to the real curl. The network panel's CLI tools get
  the same treatment: `nmcli`, `ping`, `qrencode` and `speedtest` shims
  sit first on that PATH, answering the panel's reads from a fixture
  world (the connected `HomeNet` at `192.168.8.42`, gateway `192.168.8.1`,
  PSK `correcthorse`, the tool's JSON) and recording the panel's writes
  in a state file so its reads follow them; `wl-copy` passes through to
  the real one under the scenario's display. Every invocation of either
  stand-in is logged under the run's scratch (`curl-standin.log`,
  `tool-standin.log`) so a run can show it never
  reached the network or the machine's own NetworkManager. The scenario proves the
  bar's own process runs with exactly those bus addresses and with the
  compositor's own executable directory first on its `PATH` (both read
  from `/proc/<pid>/environ`); looked up by name along that `PATH`,
  `wayland-canvas-agent-usage` — the agents widget's collector — is the
  build's copy, which the scenario's own `PATH` does not hold. Then, with
  the real bar client (qs) started by the
  compositor on those buses: every indicator is clicked with the fake pointer
  and its panel must map as a layer surface of the bar client (panels are
  told apart by their layer namespace, `wayland-canvas-panel-<name>`), hold
  the keyboard on its own surface while open, draw a card of the width the
  suite expects of that panel (read on the screenshot as the run of the
  card's fill across the indicator, with its border, within a pixel), and
  close again — by an outside click, by Escape, or by a second click of the
  icon.
  The typing check selects `CafeGuest`, focuses its password field, types
  into it, and verifies password dots on the screenshot. The panels'
  actions are then exercised against the stand-ins and proven by what the
  mocks recorded (their `org.freedesktop.DBus.Mock` call log, read with
  `busctl --address=` against the private bus): Connect sends CafeGuest's
  activation with the typed password, selecting the connected `HomeNet` and
  clicking its action row deactivates the stand-in's Wi-Fi device, the
  paired Bluetooth device's row click calls Connect (Disconnect on the
  second click), the found device's row click calls Pair, and clicking
  "Power saver" makes the stand-in's active profile `power-saver`. No
  Enter is ever sent from the password field, and the Session rows
  (Suspend, Restart, Power off, Log out) are never clicked. Indicator
  positions are read off the bar screenshot itself. The brightness widget
  is always there, its `brightnessctl` a shim that keeps one backlight in
  a state file. The weather widget and panel are
  therefore always checked: the widget shows beside the clock, and the
  panel lists the fixture's forecast days.

  The wheel is proven on the audio and brightness indicators. The
  PipeWire daemon's socket sits under `tmp/scenarios/bar/pipewire/`, named
  to the bar by `PIPEWIRE_RUNTIME_DIR`; its sink is the default, at volume
  0.50 in the widget's scale (Quickshell's volume is the cube root of
  PipeWire's channel volume), and the backlight starts at 50 %. A 120-unit
  wheel event over each indicator moves its control one step (0.55; 55 %,
  one write), a 15-unit event moves neither, and eight 15-unit events add
  up to one notch for each (0.60; 60 %).

  The network panel's names and secrets are proven the same way. The
  `qrencode` stand-in logs its argv as one line and the text it read from
  its stdin as another, so the share-as-QR check finds the `WIFI:`
  payload on the stdin line only and the password on no argv line. The
  `nmcli` stand-in writes its terse output the way the real tool does,
  with `:` and `\` behind a backslash, and the NetworkManager stand-in
  has methods that move the machine to `cafe:5G` and to `Lounge;Guest`
  (a password holding `;`, `:`, `"` and `\`): the panel must show the
  colon network as connected on its band, pin it by its own profile
  name, and share both networks as escaped payloads. The known network
  `OldCafe` is saved under a profile named `Old Cafe profile`, so
  Forget is proven by the profile's object leaving the stand-in and
  `nmcli connection delete` never being called.

  The bar's other half is the plugin host it now runs on, proven in the
  same private world on scratch XDG dirs: a broken manifest sits in the
  scratch data dir from the start (its skip shows as every bar run being
  accounted for — logo, clock and weather, one tray item, this machine's
  indicators, nothing more), a user plugin dropped in while the shell runs
  appears as the bar's second run without anything of the shell being
  touched, editing the loaded plugin's QML turns its widget into a
  labelled one and pushes the bar's left edge further right, and
  disabling it in the scratch `shell.json` removes it again — every one
  through the shell's own reload, with the skip reasons visible as
  `[plugins]` lines in the test log. A plugin whose first panel is fine
  and whose second cannot be made is skipped whole: the action that opens
  the first panel by its name opens nothing. The second output the run
  adds near its end makes exactly one new bar surface — the first
  output's bar, with its widgets, is the surface it was, not rebuilt.
  Last, an idle watch: the shell is sampled about every 10 ms for 10 s
  and must have spawned no process at all, because the reloads ride on
  change notifications, not on a poll.
  Then the theme: a foot window is mapped for its title bar and the
  overview is opened for its tabs, and both are sampled against the
  palettes in `src/core/config.h`; the theme switch (the right-most bar
  widget) is clicked and the scratch `shell.json` must carry
  `theme.mode: light` while the compositor reports light, the bar and an
  open panel are sampled light against the UI kit's palette
  (`shell_bg_light`/`shell_panel_light`, kept in sync with `UiTheme.qml`),
  the title bar and the target tab's accent fill likewise; rewriting the
  config as an edit reloads the shell and the bar that comes back is still
  light (a new bar surface proves the reload happened), and clicking the
  switch again restores dark in the config, the compositor, the bar and a
  panel. Screenshots of both modes — bar, panel, window title bar,
  overview — land in `tmp/scenarios/bar/` as `light-*`/`dark-*`.

  The overview then takes that bar's world: Super+Tab opens it, and the
  shell surfaces keep their input over it — a click on the bar's own
  background stays in the overview, the network indicator opens its
  panel inside it, a click outside the card closes the panel without
  leaving, and the indicator's next click reopens it. The panel holds
  the keyboard: typing reaches the Wi-Fi password field (seen as its
  password dots), and the panel takes the first Escape while the
  overview hears the second and closes.

  The same private world then proves the overview toolbar. A scratch
  user plugin sits in the scratch data dir from the start with one
  action button, one panel button and one menu button (its menu holds a
  glyph row and a colour-swatch row), and its one action appends its args
  to its storage — the read-back is the proof any click ran what it
  should. The toolbar must be unmapped out of the overview; entering it
  (Super+Tab) maps the toolbar as a `wayland-canvas-toolbar` layer
  surface of the shell client, its buttons read off the screenshot (the
  strip's opaque column holds nothing but its own glyphs) and its
  centring checked. The action button runs its action with its args and
  the toolbar stays; the pointer's resting place shows the button's
  label beside the strip on hover. The panel button opens the scratch
  panel through the common trigger, left of the strip and level with the
  button; a click above the card closes it and nothing more, the toolbar
  and the overview staying. The panel is opened again, and Escape — the
  panel holds the keyboard — closes it. The
  menu button expands the flyout beside the toolbar; choosing an entry
  runs its action with its
  args and folds the flyout. Escape then leaves the overview — the
  toolbar never takes the keyboard — and the slide out unmaps it with
  no panel or flyout outliving it. Screenshots of the toolbar, the
  flyout and the panel beside it are inspected on the way.

  Then adoption and the applications' preference. The machine's real
  color-scheme is read first through a child with the run's isolation
  undone (nothing else may see that environment), then an outside client
  sends `theme.set` light on the control socket — the compositor's own
  event is the only thing that could tell the shell — and the shell must
  adopt it: the bar's palette flips light, the scratch `shell.json`
  carries the adopted mode, and an edit that reloads the shell keeps it.
  The switch still works on the adopted mode, restoring dark. The run
  never writes the preference itself: it is the real session's to set, so
  the headless compositor must leave even the scratch keyfile backend the
  run points at (no `glib-2.0/settings/keyfile` under the scratch
  config), and the machine's color-scheme must read exactly as it started
  (today `prefer-dark`). The write itself is proven by the unit test
  `theme-prefs` against that same private backend.

  Then the shell's watcher on its config file, every way `shell.json` can
  change. The bar's left section ends at the logo while the scratch
  `canvas.hello` plugin is off; switching it on in the file puts its
  label past the logo, so the section's ink edge on a fresh screenshot
  and a new bar surface — counted as wlroots announces each one, since an
  address or a protocol id can come back — prove the shell reloaded and
  applied the edit. The file is saved over twice by rename (a sibling
  written and renamed over it, the inode replaced each time, the way an
  editor saves), deleted (the shell reloads on the defaults and writes
  nothing back, so the file stays missing) and created again by hand;
  then the theme switch makes the host write the file itself, which must
  reload nothing, and a rename-over after that write must still reload,
  twice around. The shell watches only the file, never its directory:
  the compositor rewrites `canvas.conf` beside it on every settings
  change, and that must not reload the shell (the settings phase proves
  it).

  Last, the `canvas.notes` plugin end to end, every change checked where
  the user sees it — the card on the screenshot — as well as in the note's
  own plain-HTML file in the scratch state: `msg action.run
  canvas.notes/create` maps one surface of the shell client named
  `wayland-canvas-canvas-canvas.notes/<id>`, placed on the plane centred
  on the parked pointer — kept on its screen and clear of the bars — at
  the rectangle its file holds, and holding the keyboard. Typing goes into the
  note where it sits; a pan leaves one card where it was put; a colour dot
  turns the file and the card green; a reload brings the note back once;
  writing past the bottom grows the card, drawn to its new height. The
  strip and the grip are pressed and held across steps, as a hand holds
  them: each press hands the drag to the compositor (`surface.move`,
  `surface.resize`), the note follows the pointer while it is held — at
  100 %, on a desktop pinched to 75 % and in the overview at its zoom —
  and stays, in its file and on screen, where it is let go. On a second
  note a word selected and made bold by the strip's B is `<b>` in the file
  and heavier on screen while the first word keeps its ink; the strip's +,
  twice on the word selected backwards, sizes that word alone two pixels
  up, the rest at the note's size, and the strip's B shows on for it; a
  selection dragged from the first word out past the note's edge keeps the
  pointer on the note while the button is held, and a size typed into the
  strip sizes all of it, each part keeping its weight, the line drawn
  taller; Ctrl+I and the strip's U set their span; the font menu,
  filtered by typing, sets an installed family for the whole note; Escape
  gives the keyboard back and a click takes it
  again; a third note left empty when the keyboard goes is deleted, file
  and all. A second output aimed at the first note hit-tests and draws it,
  and its going leaves both notes; the strips' ×s take them away, files
  included.

  Last, the `canvas.agents` plugin end to end. The bar's own `HOME` is a
  scratch one (read back from `/proc/<pid>/environ`), holding the fixture
  AI world: Claude Code transcripts with the reference screenshot's own
  day figures (811.5K today, 324.6M yesterday, 246.1M the day before,
  deduplicated), Codex rollout files and a fake `codex` app-server on the
  scratch PATH (the real CLI never runs: the fake answers the RPC
  handshake and account reads, and refuses the rate-limit read so GPT is
  signed out), a Fireworks-style JSONL, and credentials with the
  `max_20x` tier. The usage probe is pointed at the run's own loopback
  stand-in (`tests/scenarios/bar-standins/agent-usage.py`), which answers
  37 %/68.4 % (later 95 %/72 %) and records the token and beta header it
  received; the curl stand-in proves no request ever named the real
  Anthropic endpoint. The run proves the collector's own JSON (four
  families in order, titles and chips, limits shares, day and model
  figures, the signed-out texts), the widget appearing left of Bluetooth
  and hiding again when the world empties, the panel's drawn Claude mark,
  meters at their probed shares (the 95 % window in the attention
  colour), the provider-switch chips (a signed-out GPT tab with its
  sign-in card and no meters, a tokens-only Fireworks tab with the star
  mark), the signed-out Claude tab after its credentials are removed
  (card and attention meta, figures kept), the reopen probing again past
  the probe-reuse window, the panel keeping Fireworks when a day of
  gateway tokens added between two refreshes moves the gateway above it
  (the selected chip and the hero's star mark follow the provider, not
  the position), the manifest's `refreshIntervalSec` reaching the widget
  (written into the scratch `shell.json` as 2 s, the collector runs
  again within 4 s on its own, counted by the fake `codex` app-server's log), and
  both palettes — all on screenshots under `tmp/scenarios/bar/agents*.png`.

  Last, the `canvas.recording` plugin: Alt+Print opens the capture toolbar
  on its recordings and a click of its record-screen mode starts a real
  recording into the bar world's scratch Videos (never the machine's —
  the bar's own `HOME` is the scratch one). The plugin's dot is read off
  the bar screenshot itself: attention-red pixels in the right section (a
  widget the dot displaces can slide under where it sits, so the strip is
  read by colour, not by what moved); a fake-pointer click on it stops
  the recording (`state.recording` null again), the dot leaves the bar
  with it, and ffprobe reads the file as a playing screen-sized video.

  Then the toolbar's edges. The themed foot window is focused and
  Super+M minimizes it onto the shelf, and the overview that follows
  shows the toolbar on its default right edge. Then each edge the
  config can name is written into the scratch `shell.json` as an edit
  (`toolbar.position: left`, `top`, `bottom`, then `right` again) —
  each write reloads the shell, and the strip's placed box is read from
  the compositor's layer surfaces, never assumed: a column or row of
  44 px squares, 8 px from the edge (the top row below the bar),
  centred along it. A side toolbar clears nothing — the shelf keeps its
  place along the bottom — but the bottom edge must carry the shelf
  above the strip (the layout's own numbers, the same ones its
  hit-testing reads). On every edge the note button's colour flyout
  must open toward the screen's centre — its yellow swatch row read on
  the screenshot in the region the toolbar's own geometry puts the card
  — and the button's second click must fold it, the pointer parked
  clear throughout. The run leaves the overview with Escape — the
  toolbar slides out, nothing outlives it — and the config back at
  right. Screenshots land in `tmp/scenarios/bar/edges-*.png`.

  Last, the `canvas.settings` plugin end to end. The usage fixtures are
  dropped once more (with a reload) so the agents widget is back on the
  bar, and the overview's toolbar now holds a fifth button, the gear.
  Clicking it maps the settings panel as a `wayland-canvas-panel-settings`
  layer surface of the shell client; its tab row and every row the phase
  clicks are aimed from the panel's fixed metrics and cross-checked
  against the screenshot first: each tab is read as chosen from its
  accent-tint fill (exactly one), each row from a label band where the
  card lays it, each switch from the track's colour at the end its knob
  has left, each exclusive choice from its dot. The bar the panel opened
  under is remembered (address and resource id) and no write of the
  phase may replace it: the shell never reloads on a settings write. The
  Bar tab's switch on the agents row writes exactly that widget into
  `bar.hidden` in the scratch `shell.json`; the bar loses the widget's
  run with no reload, the row's switch shows off, every other stays on
  and the hidden label turns attention-red; the switch's second click
  empties the list and undoes all of it. The Toolbar tab shows Right
  chosen by default, then chooses Left, Top and Right in turn: each
  choice writes `toolbar.position` into the scratch `shell.json`, lights
  only its own dot, and moves the strip to that edge live (its placed
  box read from the compositor, the bar surface unchanged: the host
  wrote the file itself, so nothing reloads) while the open settings
  card follows it to the strip's inner side — beside a column, level
  with the gear; below the top row, centred on the gear — its tab row
  checked against the screenshot at the place the placed strip implies.
  The Shortcuts tab records a chord by pressing it (the fake keyboard's
  Super+T on the terminal row, whose key chip shrinks from Super+Return
  to Super+T): `canvas.conf` gains `terminal = Super+T`, no other line
  holds it, the running session's resolved keys give it to Terminal and
  take it from Tiling (which held it by default, so has no line to
  rewrite), and the panel stays open with the shell unreloaded while the
  compositor rewrites the file. The Gestures tab shows Three-finger hops
  chosen and the pinch switch on, then chooses Four-finger hops:
  `swipes = four-finger-hops` in the file and only that dot lit. With the
  panel closed on Escape the new chord opens a foot window (`TERMINAL` is
  pinned to `foot` for the run) while the one it replaced opens nothing.
  The panel is opened again on the Shortcuts tab and the App launcher row
  (which carries no note) is clicked: its third line, "Press the new keys
  — Esc cancels", is read off the screenshot. Escape is the capture's
  own cancel: the line goes and the panel stays open. Then the Terminal
  row, now off its default: Reset writes `terminal = Super+Return` back
  into `canvas.conf`, the running session holds the chord again and it
  opens a foot window; Clear writes `terminal = none`, the session
  holds no chord and Super+Return opens nothing; Reset, now alone on the
  row, restores the default once more. The list is wheeled to its end
  (two shots alike mean it stopped) and the Add a command row clicked: a
  draft row with a chord chip stands above it. The chip is clicked and
  Super+Y recorded: the draft shows the chord it holds (a wider chip than
  None) but `canvas.conf` gains no line, the compositor's parse errors
  stay empty and no file-error hint appears, even after a pause long
  enough for a write. The row's field is clicked and `markcmd` typed (a
  script on the run's tool PATH touching a marker file), and only Enter
  writes `Super+Y = markcmd`, with no error; the marker is absent until
  Super+Y is pressed, then present. Emptying the saved row's field (Ctrl+A,
  Backspace, Enter) saves nothing: the line still holds `markcmd`. Remove
  takes the line out of the file and the command out of the running
  session. A second draft goes the other way round: `markcmd` typed into
  its field without Enter, then the chip clicked and Super+U recorded.
  The typed text rides along, so the one write is `Super+U = markcmd`,
  once, with no file error, and the chord runs the command; Remove takes
  it out again. The list is wheeled back to its top and the App launcher
  row clicked to record again; the gear's second click closes the panel
  while it records.
  Closing while recording cancels the recording, so the keys are free at
  once — Super+Return opens a foot window (`TERMINAL` pointed at a script
  that writes what it is typed into a marker file), Escape leaves the
  overview, and a plain key typed into that window reaches its client
  while `terminal` is still `Super+Return` in `canvas.conf`.
  One earlier step, the adopt phase's hand edit of `shell.json`, is saved
  the way an editor does, renamed over the file: the shell must still
  reload on it, because it watches `shell.json` itself and not the config
  directory (the compositor rewrites `canvas.conf` there on every settings
  change).
  The Session tab, opened from the Input tab's tall card, lists the login
  choices under "When I log in" with the first one's dot lit and Save now on
  the saved row alone. A click on the saved choice writes `restore = saved`
  and moves the dot; Save now then writes `saved-session.json`, `settings.get`
  reports the time of the save, and the line under the saved choice changes
  from none saved to that time. The off and the logout choices write
  `restore = off` and `restore = logout` the same way. The bar scenario's
  compositor owns the session files (`Options::own_session_files`), as a
  login's does.
  The power phase asks Restart, Power off and Log out in turn: the row turns
  into the question with Cancel and a confirming button, a cancelled one runs
  nothing, and a `systemctl` that fails says why under its row. The Log out
  question carries the reopen switch, on with the default restore choice. With
  the choice set to `off` and a stopped foot window that never answers the
  close, the question opens with the switch off; a click turns it on, and the
  confirmed Log out sends `reopen = true`, which `session.json` holds while the
  window keeps the compositor up. The window's death ends the session and the
  run.
  Screenshots of the panel, its four tabs and both file-writing steps land
  in `tmp/scenarios/bar/` as `settings-*.png`.

  The settings key has a phase of its own (`bar-settings_key`). Super+I opens
  the settings window in the normal view, the overview down: its layer
  surface maps and the card is drawn under the top edge, centred on the
  output (its two edges read on the screenshot, half the card's width either
  side of the centre). A second Super+I closes it. In the overview the same
  two presses open and close it. Then a second output of 2000 x 1200 pixels
  is plugged in and set to scale 2, so that it is 1000 x 600 in the layout (a
  width unlike the first output's, which tells a card centred on the wrong
  output) and its bar maps. With the pointer on it, Super+I opens the
  window as a layer surface of that output, and the card hangs centred on it
  at its scale and place in the layout and not under the first output's
  centre; a second press closes it, and the output's bar goes with the
  output when it is unplugged.

## What they need

- `foot` and `grim` on `$PATH` at configure time. A scenario that cannot
  run is still registered, as a test that exits 77 and names what is
  missing: `meson test` reports it as SKIP and `meson setup` lists it under
  "Skipped tests".
- `bar` and `session` also need `qs`, `dbus-daemon`, PipeWire's daemon and
  tools, `notify-send` (`session` only) and Python with `dbus`/`gi`
  bindings: at configure time `tests/scenarios/ensure-bar-standins.sh`
  provisions a python-dbusmock venv under the git-ignored
  `tmp/bar-standins/` (or finds one already there); without them the two
  are skipped, not failed.
  Its panel-action proofs additionally need `busctl` on `$PATH` to read
  what the stand-ins recorded.
- The remote scenarios use the stand-in Mac in `remote-standins/` (an RFB
  server and an `ssh` for `$PATH`, run by the system `/usr/bin/python3` with
  `cryptography`); its README describes the world file, the log and the tools.
- `lid` and `shutdown` also need `dbus-daemon` and libsystemd (they build
  their stand-in logind with sd-bus); without them they are skipped.
- A GPU render node at run time (the headless backend still renders with
  GLES2); CI containers without `/dev/dri` cannot run them.
- Nothing else: they write only under `$CANVAS_TMP` (default: the repo's
  git-ignored `tmp/`, passed by meson) — screenshots and scratch state go to
  `tmp/scenarios/<scenario>/`, the private buses' sockets to `<tmp>/sb/`,
  `<tmp>/sb-shutdown/` and `<tmp>/bb/`, short paths because a unix socket's
  path is capped near 108 bytes.

Run with `meson test -C build --suite scenarios`, or `tools/check.sh` which
runs the `unit` suite first and then this one.
