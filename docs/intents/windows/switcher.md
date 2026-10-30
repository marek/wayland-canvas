# Window switcher

> Owns going from one window to another with the keyboard: the Alt+Tab
> panel, which windows it lists and in what order, its keys and pointer,
> and the focus keys that move to the window in a direction. Which window
> the focus passes to when one goes, and the stacking order, are in
> [window-management.md](window-management.md); the chords' place among
> the bindings is in
> [../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md).

## Requirement

Alt+Tab does what it does on Windows 11: hold Alt, press Tab, and a centred
panel shows every window, each as its picture with its icon and title; Tab
steps through them, letting go of Alt goes to the selected one. A quick
Alt+Tab only flips between the two last windows. Windows are reached from
any desktop, free area or screen, with no regard for where the camera is.

## Design considerations

- **One list, most recently used first.** The panel walks the order windows
  were last focused in ([window-management.md](window-management.md)), not
  the stacking order, so Alt+Tab Alt+Tab flips between two windows however
  they overlap. The first entry is the window that holds the focus, so the
  second is "the previous window".
- **Minimized windows come after the others**, in the same last-used order:
  a window put away is still one the user can ask for, but never stands in
  the way of the windows in use, and the common Alt+Tab never lands on one.
  Going to one restores it.
- **Which windows**: every mapped window that takes the focus — windows
  on any desktop, in a free area, on any screen, minimized or not. Shell
  surfaces, the bar and notes are not windows and are not listed.
- **The same API for every input**: chords, keys, the pointer and anything
  that would drive it later (a gesture) call the same verbs — open with a
  step, move the selection, go, cancel. The four-finger sideways swipe of
  the normal view is not one of them: it stays free
  ([../input/gestures.md](../input/gestures.md)).
- **It is the compositor's own UI**, a layer like the launcher and the
  capture UI ([../apps/launcher.md](../apps/launcher.md)): dark rounded
  card, backdrop, the theme's colours, the launcher's icon lookup. The
  pictures are the ones the overview's minimized shelf draws
  ([../canvas/overview.md](../canvas/overview.md)). Sizes, gaps and the delay
  are compile-time constants in `src/core/config.h`.

## Behavior

Opening:

| Chord | Opens with selected |
|---|---|
| `window-switcher`, Alt+Tab | the previously used window (the second entry); the first when no window holds the focus |
| `window-switcher-back`, Alt+Shift+Tab | the least recently used window (the last entry) |

- It opens on the output under the pointer, also while a screen is in the
  overview, and reaches everywhere the bindings do, the overview included.
- With one window and it focused, or with none, the chord does nothing.
- The panel centres on the output: as many columns as fit, as many rows as
  fit, a short last row centred; with more windows than rows, it scrolls to
  keep the selection in view.
- The panel is not drawn at once. Modifiers released within a short delay
  go to the previous window without the panel flashing; Tab, an arrow or
  holding past the delay shows it.

While it is open every key is the switcher's:

| Input | Effect |
|---|---|
| Tab / Shift+Tab, Left / Right | next / previous entry, wrapping round |
| Up / Down | the entry a row up / down; stops at the edge |
| the opening chords | step as Tab and Shift+Tab do, whatever they are bound to |
| Return, KP_Enter | go to the selected window |
| Escape | close; the focus stays where it was |
| moving the pointer over an entry | selects it |
| click on an entry | goes to it |
| click outside the panel | closes |
| wheel over the panel | steps |
| releasing the modifiers of the chord | goes to the selected window |

Going to a window is the restore path every restore uses (`View::activate`):
a minimized window comes back, the window is focused and raised, and the
camera moves to it on the screen under the pointer — a screen in the
overview leaves it for the window's desktop
([window-management.md](window-management.md)). A window that closes while
the panel is open leaves the list; a screen unplugged under it closes it.

The modifiers that keep the panel open are the Ctrl, Alt and Super of the
chord that opened it, and releasing any one of them goes. A chord rebound to
one without them keeps the panel open until Return, Escape or a click. While
it is open no gesture starts, and no shortcut, Super tap or client sees a
key.

A tile's icon is the first of these that gives one:

1. The window's own icon (xdg-toplevel-icon-v1,
   [../platform/protocols.md](../platform/protocols.md)). Given as buffers,
   the buffer whose size is nearest the drawn size times the output's scale,
   scaled to it; given as a name, the name through the theme lookup the
   launcher's entries use. A window that gives both is drawn by its buffers.
2. Its desktop entry's icon, by the rule that finds the entry from the app id
   ([../apps/desktop-entries.md](../apps/desktop-entries.md)).
3. The theme's icon named by the app id, as written or in lower case.
4. A square with the first letter of the title.

A name the theme does not hold gives none, and the next step answers. So does
a string a client chose that is not a name: its icon's name and its app id are
only ever theme icon names, and one with a `/` or a `..` in it (a path) gives
none, so a client cannot make the compositor open a file of its choosing. A
window that sets or unsets its icon while the panel is open is redrawn.

## Focus keys

`focus-left`, `focus-right`, `focus-up` and `focus-down` give the keyboard
to the nearest window in that direction on the screen under the pointer.
They have no default chords: they are actions the user may bind, in
`canvas.conf` or the settings window.

- The candidates are the windows that take the focus, are in sight on that
  screen and are not minimized.
- The nearest is chosen by the frames' centres, from the focused window's
  (the screen's when none of those holds the focus), by the choice the
  desktop hops make: the centre must lie within the hop cone of the
  direction, and distance off the axis counts against it
  ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)).
- The chosen window is focused and raised. With none that way, nothing
  changes. The camera never moves.
