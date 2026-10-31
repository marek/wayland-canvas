# Window management

> Owns what happens to a window as a whole: placement, focus and
> stacking, maximize, fullscreen, minimize and restore, tiling,
> resizing, closing. The title bar and its buttons are in
> [title-bars.md](title-bars.md); the key bindings in
> [../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md).

## Requirement

Windows behave the Windows way: a new window appears where you are
looking, clicking focuses and raises, maximize fills the screen minus
the bars, minimize hides, and every restore path brings you back to
the window.

## Behavior

Placement, from the first commit (so a window that starts maximized or
fullscreen fills the area around where it opens, whether it asks before
or after that commit):

| Rule | Behaviour |
|---|---|
| Centre | centred in the viewport of the output under the cursor; from the overview, centred on the target (the desktop, or the free spot) |
| Launched from the overview | centred on the target the overview had at the launch, even when the overview closed or its target moved before the window appeared: a window whose process (or an ancestor) the compositor launched from the overview in the last 30 s (launcher entries, Super+Return). A window handed to an instance already running, or started over D-Bus, cannot be traced and follows the rule above |
| Restored at login | a window a restore at login matched to a saved place ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)) opens at that place's canvas box, its size in its first configure, whatever the rules above would pick; one saved maximized or fullscreen fills the area around where its box stood, and goes back to the box when it leaves the mode. A minimized one goes to the shelf once it has mapped. An X11 window is matched and placed the same way, its class as its app id |
| Asked back by name | a window whose app asks for its state back through xdg-session-management-v1 and takes no place from a restore at login (an ordinary launch) opens where a new window would, at the size its name holds, maximized or fullscreen as it was; a minimized one goes to the shelf once it has mapped. Its saved canvas box is not used: a place from another session would put it out of sight ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)) |
| Dialog | a window with a parent — an xdg toplevel given one, an X11 window transient for another — is centred over it (by the rules above when it has none). A modal one — X11's `_NET_WM_STATE_MODAL`, or a wayland dialog made modal through xdg-dialog-v1 — floats there even on a tiled desktop: it never joins the board, so it sits over the window it blocks. A dialog that leaves its window usable tiles like any window |
| Bars | inside the area not covered by layer-shell exclusive zones |
| Title bar | clamped so the title bar is fully on screen |
| Taken spot | if another window already occupies the position, cascade by 32 px, as far as the whole frame stays inside the area the bars leave; with every such position taken, the window opens on the first again |
| Initial size | the client chooses, unless it asked to start maximized or fullscreen |

Focus and stacking — the pointer model (click-to-focus, focusing
raises) is owned by
[../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md):

| Rule | Behaviour |
|---|---|
| Click-to-focus | clicking a window focuses it and raises it |
| Click while a popup holds a grab | A press on a window of another client closes the popup (a menu) and activates that window, as in Windows: the window is focused, raised and given the keyboard exactly as with no popup open, the keyboard as soon as the grab ends. The press only does that: neither it nor its release is sent to the window's client. A press on a window of the popup's own client reaches that client, which dismisses its popup itself; the window is focused and raised all the same, and the keyboard goes to it when the popup ends. A press the compositor keeps closes the popup the same way: on a title bar or its buttons, a border, the empty canvas, a Super+drag, in the overview, and a finger's tap or drag that comes to one of them. A drag-and-drop in progress is not a popup's grab and is left to its drop |
| New window | takes the focus, except a window launched from the overview that opens where no output shows it (the overview closed, or moved on, before it appeared): the keyboard stays with the window in front of you, and a hint says where it opened ("Opened in Desktop 3", "Opened in a free area"); and a window restored at login, which leaves the focus to the restore: when every window is back, the one that had it takes it |
| Last used | the order windows were last focused in. A raise that is not a focus does not change it, and a window that maps without taking the focus joins it at the back. What passes the focus on reads this order, never the stacking order |
| Close, minimize | the focus passes to the window used most recently among those in sight on the screen the window was on (either of two when it spanned them; the one under the pointer when it was on none), whichever screen the pointer is on. A screen with nothing in sight leaves no window focused |
| Unplugged screen | a focused window only that screen showed gives the focus to the window used most recently on the screen under the pointer once the screen is gone, or to none |
| Going to a desktop | Super+N, a hop or leaving the overview onto it: the keyboard goes to the window last used there, unless the focused window is already on it; a desktop with no window leaves the keyboard where it was |
| Fullscreen | a fullscreen window is raised above the others |
| Stacking order | topmost first, with one owner: a window enters it on top when it maps (a restored one at its saved place among the restored windows), a focus or a fullscreen raises it, and an unmap takes it out; nothing else reorders it |

Maximize area, by precedence:

| Precedence | Area |
|---|---|
| 1 | the output viewport the window is visible on in normal mode (its frame centre inside the viewport) |
| 2 | else its desktop's box ([../canvas/desktops.md](../canvas/desktops.md)) |
| 3 | else a screen-sized box centred on the window |

Every step is inset by the usable area — what the bars leave free
([../platform/outputs.md](../platform/outputs.md)). A maximized
window keeps its title bar and loses its border
([title-bars.md](title-bars.md)); the pre-maximize content box is
saved and restored on unmaximize.

A maximized window carried to another desktop or screen
([../canvas/desktops.md](../canvas/desktops.md)) is fitted at once to the
area where it lands, by the same precedence: carried to a screen, the
viewport that screen rests at; carried to a desktop no screen shows, that
desktop's box. Its saved box goes with it, so unmaximize puts it back on
the desktop or screen it was carried to.

Fullscreen covers the output viewport with no decorations at all, and
is raised. A window that would cover other windows goes to a desktop of
its own instead, the way macOS gives it a space of its own, so the desktop
it leaves keeps the rest as it was; a window alone there goes fullscreen
in place, as Windows does
([../canvas/desktops.md](../canvas/desktops.md)):

| Subject | Rule |
|---|---|
| When | an open window going fullscreen — its own request, Super+F, a foreign-toplevel request — while another window stands in the area it would cover; its own dialogs and an X11 menu do not count. A window that opens fullscreen opens in place |
| Where | a new desktop, numbered as any, in the first free slot beside the desktop it was on (Super+N's slot order, overlapping no desktop), or beside the area it covered when it stood on none; its dialogs go with it |
| The view | the screen showing it goes to that desktop and the window has the keyboard; a window no screen shows gets its desktop without the view moving, and so does a window a restore at login brings back fullscreen: the screens stay where the saved views put them |
| Meanwhile | the desktop is like any other: hops, Super+N and the overview reach it |
| Back | leaving fullscreen by any path — its own request, Super+F, a maximize — puts the window and its dialogs back where they came from and removes the desktop; a screen still on that desktop goes back to the one the window came from |
| Closed | a window closed while fullscreen takes its desktop with it, and a screen on it goes back the same way |
| Moved | a fullscreen window carried to another desktop or screen ([../canvas/desktops.md](../canvas/desktops.md)) covers where it lands, by the rules above: in place when alone there, on a desktop of its own beside the landing when it would cover other windows, and then the screen it landed on goes there. A window already on a desktop of its own is not carried: that desktop is its place until it leaves fullscreen, and a hint says so |

Minimize hides the window from rendering and from input; the state is
published on its foreign-toplevel handle
([../platform/protocols.md](../platform/protocols.md)). Restoring a
window always brings you to it: it is un-minimized, focused, raised,
and the camera moves to it: to its desktop at that desktop's scale when
it is on one, else to a view centred on the window, and a screen in the
overview leaves the overview with the move.

| Restore path | Rule |
|---|---|
| Overview shelf | clicking a shelf item restores that window and zooms to it ([../canvas/overview.md](../canvas/overview.md)) |
| App bar | clicking an app's entry goes to its window the same way, minimized or not ([../shell/app-bar.md](../shell/app-bar.md)); the control socket's `window.focus` is that path for any client ([../platform/ipc.md](../platform/ipc.md)) |
| Key | Super+Shift+M restores the last minimized window |
| Activation | an xdg-activation request carrying a token granted for real input |
| Foreign-toplevel | an activate request from a foreign-toplevel-management client |

Tiling contract — when a desktop's tiling is on and which windows it takes
is decided in [../canvas/desktops.md](../canvas/desktops.md); what tiling
does to each of them is:

| Rule | Behaviour |
|---|---|
| Layout | a board of slices (the whole, halves, quarters) filling the desktop's area inset by the bars, with gaps (`TILE_GAP`); a join never moves the windows already on the board |
| Placement | a window opened on a tiled desktop takes the largest free slice, or halves the largest held one, not the usual new-window spot; a window restored at login takes the slice it held when that is free |
| Client | each tiled window is told it is tiled; told it no longer is when it leaves the board or tiling goes off |
| Move, resize | allowed; a move release swaps slices with the window under the drop or takes the largest free slice under it, a resize release returns the window to its own slice |
| States | maximize and fullscreen take a window out of the layout while in that state but keep its slice reserved; leaving the state returns it to that slice; minimize frees the slice while remembering it |

Resizing:

| Rule | Behaviour |
|---|---|
| Anchor | the edge opposite the grab stays fixed for the whole resize |
| End | anchoring lasts until the client acks the configure that ended the resize — the client's final commit arrives after the button release, so stopping the anchor at release lets the trailing edge drift ([../bugs/resize-anchor-lost-on-release.md](../bugs/resize-anchor-lost-on-release.md)) |

Close destroys the window. It is reached from the caption close button
([title-bars.md](title-bars.md)), the close keys
([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)),
and a foreign-toplevel close request, all with the same effect.

## Design considerations

- **Free areas are first-class** ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md)):
  a window can be visible on an output while belonging to no desktop,
  so maximize falls back from the screen it is on, to its desktop, to
  a screen-shaped box around itself — it never fails to find an area.
- **The saved box is the content box**, not the frame, so unmaximize
  puts back exactly what the client had before.
- **One answer to what a window is.** A window is ordinary, a dialog that
  leaves its window usable, a modal dialog, or placed by its own client
  (an X11 menu, tooltip or drag icon). Its shell answers which once, and
  every rule — where it opens, whether it takes a slice of a board,
  whether it is given the keyboard — reads that answer
  (`src/windows/view_kind.h`), never the shell's own flags. A rule that
  asks the shells itself misses a way in: a modal dialog kept off the
  board when it opens joins it when tiling is switched off and on.

## Error states, corner cases

- Minimizing while nothing else is visible leaves the desktop empty;
  no window is focused.
- A window placed from the overview lands on the target whether the
  target is a desktop or a free spot — a free spot is as good a place
  to open an app as a desktop.
- A fullscreen window's own desktop abandoned or combined away: the
  window stays fullscreen where it then is, and leaving fullscreen
  still puts it back where it came from.

## Cross-links

- [title-bars.md](title-bars.md) — the bar, the buttons, resize zones.
- [../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)
  — the bindings table, pointer focus, Super+drag.
- [../canvas/infinite-canvas.md](../canvas/infinite-canvas.md),
  [../canvas/desktops.md](../canvas/desktops.md),
  [../canvas/overview.md](../canvas/overview.md) — where windows live
  and the shelf they are restored from.
- [../platform/protocols.md](../platform/protocols.md),
  [../platform/outputs.md](../platform/outputs.md) — foreign-toplevel,
  activation, the usable area.
- [../bugs/resize-anchor-lost-on-release.md](../bugs/resize-anchor-lost-on-release.md)
  — the resize-anchor case study.
