# Keyboard and pointer

> Owns the key bindings — every action, its name and its default keys —
> the Super tap, and the pointer model: focus, drags, scroll, touchpad
> settings, nested-mode notes. How the keys are changed is
> [config-file.md](config-file.md); title bars and their hit zones are
> [../windows/title-bars.md](../windows/title-bars.md); window states and
> placement [../windows/window-management.md](../windows/window-management.md);
> the launcher [../apps/launcher.md](../apps/launcher.md); touchpad gestures
> [gestures.md](gestures.md).

## Requirement

Super (the Windows / logo key) is the compositor's key: every default canvas
shortcut includes it but Windows' own Alt+F4 and Alt+Tab, so other
application shortcuts reach the client. Super+Space opens the app launcher. Every shortcut is the user's to
change, in `canvas.conf` or by pressing the new keys in the settings window.

## Design considerations

- **Every canvas shortcut includes Super** because Ctrl+arrows, Ctrl+D,
  Alt+arrows and Ctrl+F4 are application vocabulary; taking them would
  break apps. The device-level tests hold this rule, and
  [../bugs/grabs-that-never-ended.md](../bugs/grabs-that-never-ended.md)
  tells how they caught the exception.
- **Super+Space opens the launcher**, the chord the user's other desktop
  opens apps with. A lone Super tap runs nothing by default; it is a key the
  user can give any action (`Super` in [config-file.md](config-file.md)),
  and the moment Super is used with another key it is only a modifier. A
  double tap goes back from a look away by default.
- **Shortcuts are written on the first layout.** A key is matched by the
  symbols it produces, then by its unshifted symbol on the active layout, and
  then, while the active layout is not the first, by the first layout's: with
  `us,ru` on its Russian layout Super+T still runs the chord `Super+T`. The
  shortcut recorder records a letter key as the first layout's letter, so a
  chord recorded on the Russian layout reads `Super+T` too.
- **The table below is the defaults.** `canvas.conf` changes any action's
  keys ([config-file.md](config-file.md)), and the settings window records
  new ones by pressing them ([../shell/settings.md](../shell/settings.md)).
  The way out stays fixed: VT switching is in no file and no chord takes it,
  not even a client's shortcuts inhibitor, and neither is the one chord that
  takes the shortcuts back from a window that holds every key (Super+Escape).
- **Windows' own virtual-desktop keys are kept** (Super+Ctrl+arrows,
  Super+Ctrl+D, Super+Ctrl+F4), so the habits transfer.
- **Click-to-focus with raise** is the Windows pointer model the title
  bars belong to ([../windows/title-bars.md](../windows/title-bars.md)).
- **A shell surface that takes typing gets the keyboard as it appears**
  (a panel, a launcher): what a click opened is typed into at once, and
  Escape closes it, without a second click. Focusing a window takes the
  keyboard back; a lock screen's exclusive claim beats both.

## Behavior

### Bindings

| Default keys | Name in `canvas.conf` | Action |
|---|---|---|
| Super+Space | `launcher` | App launcher ([../apps/launcher.md](../apps/launcher.md)) |
| Super+Return | `terminal` | Terminal: `$TERMINAL`, else `foot` |
| Super+C / Super+V | `copy` / `paste` | Copy / paste in the app with the keyboard: it is sent Ctrl+Insert / Shift+Insert, the chord GTK, Qt, Chrome and Electron apps take natively and terminals are set to take; rebindable like every shortcut |
| Super+Q, Alt+F4 | `close` | Close the window ([../windows/window-management.md](../windows/window-management.md)) |
| Super+M / Super+Shift+M | `minimize` / `restore` | Minimize / restore the last minimized window |
| Alt+Tab / Alt+Shift+Tab | `window-switcher` / `window-switcher-back` | The window switcher, opening on the previous / the least recently used window; Alt held, Tab steps, letting go goes; reaches the overview too ([../windows/switcher.md](../windows/switcher.md)) |
| — | `focus-left` … `focus-down` | Give the keyboard to the nearest window that way on the screen under the pointer; unbound by default ([../windows/switcher.md](../windows/switcher.md)) |
| Super+arrows | `snap-left`, `snap-right`, `snap-up`, `snap-down` | On a tiled desktop, step the focused window's slice: the far half becomes the whole, the whole the near half, the near half stays (both orders reach the quarters); covered windows are pushed into the largest free slice, or the halving splits one. On a floating desktop only `snap-up` does anything: maximize toggle |
| Super+F | `fullscreen` | Fullscreen toggle |
| Super+Tab, Super+W | `overview` | Overview toggle ([../canvas/overview.md](../canvas/overview.md)) |
| Super+Ctrl+Arrows | `hop-left` … `hop-down` | Hop, as a 3-finger swipe does: the desktop in that direction; none that way, the view stays ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)) |
| Super+Ctrl+Shift+Arrows | `move-left` … `move-down` | Move the focused window to that desktop and follow; the window's restore box, maximize and board go with it ([../canvas/desktops.md](../canvas/desktops.md)) |
| Super+Alt+1..9 | `move-to-desktop-1` … `move-to-desktop-9` | Move the focused window to desktop N and follow, making desktop N beside desktop 1 first when it does not exist, as `desktop-N` does ([../canvas/desktops.md](../canvas/desktops.md)) |
| Super+Shift+Arrows | `move-to-screen-left` … `move-to-screen-down` | Move the focused window to the screen that way in the output layout, to the same place in that screen's view; the cameras and the focus stay, and with no screen that way nothing happens ([../canvas/desktops.md](../canvas/desktops.md), [../platform/outputs.md](../platform/outputs.md)) |
| Super+Alt+Arrows | `pan-left` … `pan-down` | Look away by a third of a screen ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)) |
| Double Super (`Super Super`) | `pan-back` | Back to the view a look away left: the drags, scrolls and keys that panned it undone at once ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)) |
| Super+Ctrl+D | `pin-desktop` | Pin the current view as a new desktop ([../canvas/desktops.md](../canvas/desktops.md)) |
| Super+Ctrl+F4 | `abandon-desktop` | Abandon the current desktop ([../canvas/desktops.md](../canvas/desktops.md)) |
| Super+T | `tiling` | Switch tiling on or off for the current desktop; a free view is pinned as a desktop first ([../canvas/desktops.md](../canvas/desktops.md)) |
| Super+1..9 | `desktop-1` … `desktop-9` | Go to desktop N, making it beside desktop 1 first when it does not exist ([../canvas/desktops.md](../canvas/desktops.md)) |
| Super+0 | `zoom-reset` | Return the view to 100 %: the desktop shown ([../canvas/desktops.md](../canvas/desktops.md)), or a free view ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)) |
| Super+Equal / Super+Minus | `zoom-in` / `zoom-out` | Scale the desktop shown 10 % up or down, landing on the pinch's steps ([../canvas/desktops.md](../canvas/desktops.md)); Super+Plus and the keypad's + and − do the same |
| Super+Shift+3 / 4 / 5 | `shot-screen` / `capture-pick` / `capture-toolbar` | Whole-screen shot / the capture picker / the capture toolbar ([../apps/capture.md](../apps/capture.md)); with Ctrl added, the `-copy` action of each copies the shot |
| Print / Shift+Print / Alt+Print | `capture-pick` / `shot-screen` / `record-stop` | The picker / whole-screen shot / stop a recording, else the toolbar on its recording choices; Ctrl added, the `-copy` actions ([../apps/capture.md](../apps/capture.md)) |
| Super+I | `settings` | Open the settings window, or close it when it is open, in the normal view and in the overview ([../shell/settings.md](../shell/settings.md)) |
| Super+L | `lock` | Lock the screen ([../shell/lock.md](../shell/lock.md)) |
| Super+Ctrl+N | `night-light` | The night light on or off ([../render/night-light.md](../render/night-light.md)) |
| Super+N / Super+Shift+N | `notifications-dismiss` / `notifications-dismiss-all` | Take the newest popup, or every popup, off the screen ([../shell/notifications.md](../shell/notifications.md)) |
| XF86AudioRaiseVolume / LowerVolume / Mute / MicMute | `volume-up` / `volume-down` / `volume-mute` / `mic-mute` | Run the audio plugin's action: the default speakers 5 % up or down, muted, or the default microphone muted ([../shell/bar.md](../shell/bar.md)); each shows its level on the screen under the cursor |
| XF86MonBrightnessUp / Down | `brightness-up` / `brightness-down` | The backlight 5 % up or down, never below the minimum the brightness plugin keeps, and its level on screen |
| XF86AudioPlay, XF86AudioPause / Next / Prev | `media-play-pause` / `media-next` / `media-previous` | The active music player (MPRIS) plays or pauses, skips to the next track, goes back to the previous |
| Super+Shift+E, Ctrl+Alt+Backspace | `quit` | End the session, asking first: one press shows a hint naming the chord for a moment; the chord again within it asks every window to close, and the compositor ends once none is left. Windows still open after a wait are counted in a hint, and one more press ends the session at once |
| Ctrl+Alt+F1..F12 | — | Switch to that VT; fixed. Matched by the F key held with exactly Ctrl+Alt and by the symbol a keymap gives that chord (`XF86Switch_VT_n`), on every path: normal, overview, a layer holding the keyboard, locked |
| Super+Escape | — | Take the shortcuts back from the window that holds every key (below); fixed, in no file, matched by the Escape key held with exactly Super while a window's inhibitor is active. The window is told its inhibitor is inactive, a hint says "Shortcuts are back", and the chords are the compositor's until that window gets the keyboard again |
| In the overview | `[overview]`: `hop-left` … `hop-down`, `go`, `back`, `abandon`, `tiling`, `combine`, `new-desktop`, `zoom-reset`, `zoom-in`, `zoom-out`, `leave` | Arrows hop, Return go, Esc back, Delete/BackSpace abandon, `t` switch tiling, `m` combine, `n` new desktop, `0` the target desktop back to 100 %, `+`/`−` zoom, Super+Tab / Super+W leave ([../canvas/overview.md](../canvas/overview.md)) |

- A binding matches the keysym the layout produces, lower-cased, and —
  for the shot chords' digits — the key's unshifted symbol as well, so
  Super+Shift+3 is `3` on a US layout where Shift+3 is `#`.
- Super+Ctrl+arrows and its kin are Windows' own virtual-desktop keys.
- Alt+F4 and Alt+Tab are the default bindings without Super, for Windows parity: Alt+F4 closes the window, Alt+Tab (with Shift) switches windows.
- In the overview its own keys come first, then the capture chords, the
  launcher, the terminal, and the `[commands]` and `[actions]` chords; every
  other key does nothing there. The capture chords also work while the capture UI holds
  the keyboard, so the chord that opened it closes it.
- The media keys (volume, mute, microphone, brightness, play/pause, next,
  previous) reach everywhere the capture chords do, and also while a panel
  of the shell holds the keyboard: they are keys that type nothing, wanted
  with a window, the overview or a panel in front. Only the lock keeps them
  from the session. Each runs a plugin action
  ([../shell/plugins.md](../shell/plugins.md)): the compositor holds the key,
  the audio and brightness plugins do the work. Any plugin action can take
  a chord the same way, in `[actions]` of `canvas.conf`
  ([config-file.md](config-file.md)).
- An action says where its chords apply (the capture actions' before all
  else, as are the media keys', the launcher's and the terminal's also in the overview); the group
  the settings window files it under decides nothing about a key. Every
  action in the registry has something to run, so no bound key passes to
  the client instead.
- While the launcher is open, its own keys close it.
- A lone Super tap runs whichever action holds `Super`, in the normal view
  and in the overview. Two lone taps within a compile-time interval
  (`src/core/config.h`) are the double tap, which runs the action holding
  `Super Super`. While an action holds the double tap, a single tap's own
  action runs only once that interval has passed without a second tap;
  with none, a single tap runs at once.
- Sizes, colours and tuning stay in `src/core/config.h` (dwl-style: edit and
  rebuild).

### Pointer

| Subject | Rule |
|---|---|
| Focus | Click-to-focus, and the click raises the window |
| A button held on a client | The surface the press reached — a window, a shell surface, a note — keeps the pointer until the last button is released, past its edges too, in its own coordinates at the zoom the press was made at: a text selection or a slider dragged out of it still follows the pointer (Wayland's implicit grab, as other compositors keep it). A drag-and-drop the client starts and a drag it hands to the compositor take the pointer from there |
| A client's pointer constraint | A client may ask for the pointer locked in place or confined to a region of its surface (pointer-constraints-v1), with relative-pointer for the motion. The constraint is active exactly while its surface has the pointer focus and its window has the keyboard, and stands down the moment either moves on. Locked: the cursor does not move, no `wl_pointer` motion is sent, and the client is told the motion as relative motion, in its own px; when the lock ends the cursor goes to the position hint the client gave, if it gave one. Confined: the cursor stays inside the region as drawn — the region is in the surface's px, so on a zoomed canvas it is the region scaled with the window — and a region or a canvas that moves under the cursor pulls it to the nearest point inside. A compositor grab (Super+drag, a title-bar drag, a resize) moves the cursor as ever and the constraint holds again after it; an absolute pointer is held the same way |
| Drag over a window | Title-bar drag and edge/corner resize: [../windows/title-bars.md](../windows/title-bars.md) |
| Super+left-drag / Super+right-drag | Move / resize from anywhere on the window ([../windows/window-management.md](../windows/window-management.md)) |
| Press vs drag | A press becomes a drag only past a small travel (compile-time, `src/core/config.h`); under it, the release is a click |
| Super with a drag on empty canvas, Super with a scroll anywhere, Ctrl not held | Looks away ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)) |
| Super+Ctrl with a scroll, in the normal view | Scales the desktop shown by the distance scrolled, as the zoom keys do: scrolling up zooms in ([../canvas/desktops.md](../canvas/desktops.md)) |
| A drag or a scroll on empty canvas, without Super | Nothing moves; a press there is a click |
| Scroll over a client | Scrolls the client, unless Super is held |
| In the overview | Pointer actions are [../canvas/overview.md](../canvas/overview.md)'s |

### Keyboard focus

| Holder | Rule |
|---|---|
| The focused window | Has the keyboard unless a shell surface above the windows holds it |
| A shell surface on the top or overlay layer asking for the keyboard on demand | Gets it when it appears and when it is clicked; gives it back to the focused window when it goes, when it stops asking for it, when a window is focused, or when a press lands on the empty canvas |
| A shell surface asking for the keyboard exclusively | Holds it while mapped, the topmost first; windows and on-demand surfaces cannot take it |
| A popup holding a grab (a menu) | Its client keeps the keyboard while the grab lasts. A move of the keyboard the compositor makes meanwhile (a click, a window that opens, the switcher) is not lost: the keyboard goes to where it last asked the moment the grab ends, and a press on another client's window ends the grab, as does a press the compositor keeps itself ([../windows/window-management.md](../windows/window-management.md)). The compositor giving the keyboard to a surface of its own ends it as well, before the keyboard moves — the session locking, the locker's surface taking it again, a shell surface asking for it exclusively — so the popup's client is told it is done and no key typed after that reaches it. A drag-and-drop in progress is not ended by any of these: it takes every key while it lasts, so no client sees one, and the keyboard goes to its new holder when the drop or the cancel ends the drag |
| No keyboard connected yet | Focus is assigned all the same, and the seat offers a keyboard from the start, so clients are ready: the first keyboard to connect (an on-screen one, `wtype`) types into the focus from its first key |
| The password dialog | Holds the keyboard exclusively while it is open, so no part of a password reaches a window ([../shell/password-dialog.md](../shell/password-dialog.md)) |
| A locked session | The locker's surface holds the keyboard; nothing else sees a key, and only VT switching is still a compositor chord ([../shell/lock.md](../shell/lock.md)) |
| A chord being recorded for the settings | The compositor takes every key, modifiers included, until the chord is pressed or the recording is cancelled: nothing runs and no surface sees them ([../shell/settings.md](../shell/settings.md)) |
| A window whose keyboard-shortcuts inhibitor is active | Every key, modifiers included, while it has the keyboard: no canvas shortcut, no Super tap and no capture chord runs, and VT switching and Super+Escape are the only chords the compositor still takes. The inhibitor is honoured whenever a client asks and is suspended the moment the keyboard moves to another surface, so a virtual machine, a remote desktop or a game gets Super+T and Alt+Tab, and the way back to the compositor is the click or the chord on another window, or Super+Escape when none can be reached (a fullscreen window). A compositor UI that holds the keyboard (the launcher, the capture UI) keeps it |

### Who takes an event first

The compositor's own UIs take keys, the pointer, touch and the pen before
the overview and the bindings do, and are drawn over everything, the
capture UI above the launcher.

| Holder | Takes |
|---|---|
| A locked session | Everything ([../shell/lock.md](../shell/lock.md)); no UI below it is reached |
| A chord being recorded | Every key |
| A window with an active shortcuts inhibitor | Every key but VT switching and Super+Escape, while it has the keyboard; a compositor UI above it that holds the keyboard takes the keys first |
| The capture UI | Every key while its picker, toolbar or countdown is up; the pointer, a touch, the pen and a scroll wherever its picker, toolbar or thumbnail is; every swipe and pinch while it holds the keyboard ([../apps/capture.md](../apps/capture.md)) |
| The launcher | Every key while it is open; the pointer, a touch and the pen on the output it is open on (a press outside its panel closes it); a scroll over its panel ([../apps/launcher.md](../apps/launcher.md)) |
| The overview, then the bindings | What is left |
| The input method, then the focused client | What the bindings left, while a text input is active: the input method's keyboard grab first; the keys it did not use come back from its virtual keyboard and go to the client as they are |

A lone Super tap still runs its action while the launcher is open, and does
nothing while the capture UI holds the keyboard.

### Text input and the input method

A client's text field (text-input-v3) and the input method that composes for
it (input-method-v2: fcitx5, ibus) are joined by the compositor, which is
their relay.

| Subject | Rule |
|---|---|
| Which text input | The one of the client that has the keyboard. It is entered when its surface — a window, or a shell surface that holds the keyboard — gets the keyboard and left when the keyboard moves on, so a click on another window, a shell surface taking the keyboard and a closing window all move it. A client's text input is entered only while an input method is running; one that starts later enters the focused window's at once, and one that goes leaves it again |
| Text input to input method | A text input that enables itself activates the input method, which is sent the text around the cursor, why it changed, the content type and, with `done`, all of it at once; a change of that state, or a disable, or the window losing the keyboard, is sent the same way. One input method serves the seat; a second is told it is unavailable |
| Input method to text input | A pre-edit string, a commit string and a delete of the text around the cursor are sent to the client's text input, in that `done`; the compositor applies nothing itself |
| The keys | While a text input is active the input method holds the keyboard: the keys a client would get go to its keyboard grab, modifiers included, with the keymap the keyboard has. They are matched against the bindings first, and a key the compositor took, or a layer or the overview holds, never reaches the grab; a window's shortcuts inhibitor changes only what the bindings take, so its keys pass through the grab like any client's. When the grab goes (the text input is disabled, the window loses the keyboard, the input method quits) the client is told the modifiers it missed |
| The popup | The input method's candidate surface is drawn beside the text cursor the text input gave. It is below the cursor and flush with its left edge, flush with its right edge instead when the screen has more room to the left than to the right of it, and above the cursor when the screen has more room above than below, so it stays on the screen. For a window, or a surface a plugin placed on the plane, it is at the window's place and zoom, as an xdg popup is; for a shell surface on a screen it is on that screen, at full size. The input method is told the cursor's rectangle in the popup's own px whenever either moves. A text input that gave no rectangle has the whole surface as its cursor |
| No input method | Keys go to the client as they always did, and its text input is simply not entered |

### Devices

Every row is a setting of `[input]` ([config-file.md](config-file.md)); the
defaults are what the compositor did before the settings existed. A change in
the file applies live to every device and to devices that connect later; a
setting a device has no control for leaves it as libinput has it.

| Setting | Rule |
|---|---|
| Keyboard layout | `keyboard-layout`, `keyboard-variant`, `keyboard-model` and `keyboard-options` are xkbcommon's rules names (comma-separated for several layouts); empty is xkbcommon's default, which honours `XKB_DEFAULT_*`. Every keyboard without a keymap of its own is recompiled on reload and clients are sent the new keymap; names that do not compile change nothing |
| Key repeat | `repeat-rate` per second (`off` stops it), default 25; `repeat-delay` in ms, default 600 |
| Tap to click | `tap-to-click`, default on: one finger is a left click, two a right click, three a middle click |
| Pressing the pad | `touchpad-click = fingers` (default): two fingers pressed anywhere are a right click, three a middle click (libinput's clickfinger method); `areas`: the pad's bottom-right corner is the right button |
| Disable touchpad while typing | `disable-while-typing`, default on |
| Pointer speed | `mouse-speed` and `touchpad-speed`, -100 … 100 (libinput's acceleration speed times 100), default 0 |
| Acceleration | `mouse-acceleration` and `touchpad-acceleration`: `adaptive` (default) speeds the pointer up with the device's speed, `flat` keeps it one to one |
| Left-handed | `left-handed`, default off: swaps the left and right buttons of the mouse and the touchpad |
| Mouse-wheel scrolling | Natural, unless `[gestures] mouse-scroll = traditional` ([gestures.md](gestures.md)) |
| Touchpad scrolling | Natural, unless `[gestures] touchpad-scroll = traditional`; looking away has its own switch ([gestures.md](gestures.md)) |

## Error states, corner cases

- **A canvas shortcut pressed with the overview open**: the overview's
  own unmodified keys (`t`, `m`, `n`, arrows) act on it; windows receive
  no keys while the compositor owns the view
  ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)), so
  nothing is stolen. A shell surface holding the keyboard (a panel, the
  note editor) takes the keys before the overview does.
- **A lone Super tap or a double tap nested inside another compositor**:
  passes through to the host, so the host's own Super bindings keep
  working; only on its own outputs does a tap run the action that holds
  it.
- **Gestures while a client holds a pointer grab**: compositor gestures
  still act on the canvas ([gestures.md](gestures.md)); client-bound
  gestures follow the client's grab.
- **The session locking while a button is held on a client**: the lock
  takes the pointer and the hold ends, so after the unlock the pointer
  goes to what is under it, not back to the surface the press reached.
- **The quit chord with windows that do not close**: the session stays up
  and a hint says how many windows are still open; a window that closes
  meanwhile is not counted, and one more press of the chord ends the
  session whatever is open; once the hint lapses the quit is over, the next
  press asks again and the session's state is kept current again
  ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)). The
  chord pressed while the windows are being asked does nothing more. The
  control socket's `quit` never asks, so a
  script ends the session at once; its `logout` takes the same asking path
  the chord does from its second press, for the power panel
  ([../platform/ipc.md](../platform/ipc.md)).

## Cross-links

- [config-file.md](config-file.md), [gestures.md](gestures.md),
  [touch-and-pen.md](touch-and-pen.md),
  [../shell/settings.md](../shell/settings.md),
  [../canvas/infinite-canvas.md](../canvas/infinite-canvas.md),
  [../canvas/desktops.md](../canvas/desktops.md),
  [../canvas/overview.md](../canvas/overview.md),
  [../windows/title-bars.md](../windows/title-bars.md),
  [../windows/window-management.md](../windows/window-management.md),
  [../apps/launcher.md](../apps/launcher.md),
  [../bugs/grabs-that-never-ended.md](../bugs/grabs-that-never-ended.md),
  [../workspace/build-and-run.md](../workspace/build-and-run.md).
