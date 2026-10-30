# Virtual desktops

> Owns what a desktop is, membership, ids, a desktop's scale and tiling,
> and the desktop operations: create, abandon, combine. The plane desktops
> sit on is [infinite-canvas.md](infinite-canvas.md); the gestures and UI
> that invoke the operations are in [overview.md](overview.md) and
> [../input/gestures.md](../input/gestures.md).

## Requirement

A desktop is a rectangle the user positions over the windows however they
want; moving a desktop frame never moves a window. Each desktop has its
own scale, set with Super and a two-finger pinch, with the zoom keys or
Super+Ctrl and a scroll, and returned to 100 % with Super+0: the scale enlarges or shrinks the desktop's picture, and the
windows on it keep their size and layout and stay usable at it. Each
desktop can be switched to tiling: while it is on, the desktop keeps its
windows tiled, and every window opened on it joins the tiling, a modal
dialog aside: it floats over the window it blocks
([../windows/window-management.md](../windows/window-management.md)).

## Design considerations

- **Frames, not containers.** A desktop is a mark laid over the plane,
  so it can be dragged anywhere without disturbing what it covers, and
  abandoning it never disturbs the windows inside it. The canvas is the
  storage; a desktop is a convenience on top of it
  ([infinite-canvas.md](infinite-canvas.md)).
- **Membership by frame centre** is a single rule that needs no
  bookkeeping when frames or windows move: a window belongs to the
  desktop its frame centre lies in, or to none. A tiled desktop's board is
  the one exception: it holds the windows it tiled until one leaves it,
  because a zoom moves the frame's edges past windows that stay put, and a
  board that dropped them there would lose them
  ([../bugs/zoom-collapsed-the-grid.md](../bugs/zoom-collapsed-the-grid.md)).
- **Combine keeps relative layout**, translating by the offset between
  the two desktops, so a working arrangement survives the merge.
- **One owner for what a frame does to windows.** Removing a desktop,
  moving it, abandoning it and combining into it are the canvas's
  actions, whether a tab, a key, a gesture or a drag asks. So is
  carrying a window to another desktop or screen. They alone decide
  what happens to windows (a moved tiled desktop carries its windows; a
  removed one drops them from its board; a carried window takes its
  restore box and leaves its board), so no way in differs from another.
- **Ids are the smallest unused number**, matching Windows' virtual
  desktop numbering that `Super+1..9` addresses
  ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)).
  The exceptions are a desktop `Super+N` makes, which takes the number N it
  was asked for, so the chord's promise holds, and the desktops a login brings
  back, which keep the numbers they had, so a saved window finds its desktop.
- **Scale and tiling belong to the desktop**, not to the screen or a
  window, so going to a desktop brings its scale and its layout with it.
  A free view has neither: asking a free view for a scale or for tiling
  pins it as a desktop first.
- **A scale scales the picture, never the layout.** Zooming is done many
  times in a row; if each zoom resized windows or re-placed a board, every
  zoom would rearrange what the user arranged. So the windows keep their
  size, place and layout, their clients are not told, and the compositor
  scales what they drew: soft above 100 %, which is why the way back to
  100 % is one key.

## Behavior

| Subject | Rule |
|---|---|
| Definition | A rectangle on the canvas that fills the screen at the desktop's scale: the output's logical size, when the desktop is made, divided by the scale |
| Appearance | A dashed outline |
| Membership | A window belongs to the desktop its frame centre lies in, or to the tiled desktop whose board holds it |
| Overlapping frames | The topmost frame containing the centre owns the window |
| First desktop | Desktop 1 exists from the start, at the first output's initial view, unless a login brings desktops back: the desktops the last session ended with take its place, each numbered, framed, scaled and tiled as it was, before any window maps ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)) |
| A screen of its own | an output whose view holds no desktop when it comes up, at startup or plugged in later, gets the smallest unused number there, at its layout box; a screen a login brings a view back for comes up on that view instead ([../platform/outputs.md](../platform/outputs.md)) |
| Ids | Smallest unused number; a desktop `Super+N` makes is numbered N, and one a login brings back keeps its number |

### Create

| Way | Result |
|---|---|
| Right click (a two-finger tap or press) on empty overview canvas | A new desktop at that spot |
| `n` in the overview | A new desktop at the target centre if that is a free spot, else at the cursor ([overview.md](overview.md)) |
| Super+Ctrl+D | Pins the current view as a new desktop |
| `Super+N` (`desktop-N`) | Goes to desktop N, making it first when it does not exist: beside desktop 1, in the slot order below |
| A window going fullscreen over others | A desktop of its own, numbered as any, in the first free slot beside its desktop by the slot order below; it goes when the window leaves fullscreen ([../windows/window-management.md](../windows/window-management.md)) |

A desktop `Super+N` makes is numbered N and goes beside desktop 1 in a
fixed slot order, clockwise from the top: the four sides first (up,
right, down, left), then the four corners (top-right, bottom-right,
bottom-left, top-left); desktop N wants slot N - 1 of that order, and
desktop 1 the anchor cell itself. A slot is taken when the frame it
would give overlaps any existing desktop's frame — a made desktop never
overlaps another — and the search passes on through the ring's order,
wrapping round its start; with every slot of the ring taken it repeats
one ring further out, a ring being its four sides, its four corners,
then the rest clockwise from the top. A made desktop is screen-sized at
100 %; one in a side slot sits directly beside desktop 1's frame, across
the desktop gap (a compile-time constant in `src/core/config.h`) and
centred along that side, whatever desktop 1's scale, and each further
cell is one frame and one gap on. With desktop 1 itself abandoned, the
anchor is the first output's initial view, where desktop 1 is made at
start-up.

### Abandon

Remove the desktop — with its tab's Abandon button, a right click on
its tab or its interior clear of windows, Delete in the overview, or a
4-finger sideways swipe ([overview.md](overview.md)). Its windows stay
on the canvas where they are; each keeps belonging to whatever
desktop's frame covers its centre, or to none.

### Combine

The other desktop's windows move into this one, keeping their relative
layout (translated by the offset between the desktops); the other
desktop is removed. Every window the other desktop holds goes, a
minimized one too: it is not drawn, but it keeps the place it comes
back to, and that place moves with the rest; it joins a tiled desktop's
board when it is restored. The combine is into the desktop under the
pointer or the target ([overview.md](overview.md)); the source is the
nearest other desktop.

### Move a window

A window is carried to another desktop or to another screen by the
canvas, whichever key asks: the move keys to the desktop that way, the
numbered ones, the keys to the screen that way
([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)).
A window moved to a desktop goes there as if the two desktops' centres
were one point; a window moved to a screen lands at the same share of
the way across and down the view that screen rests at as it had in the
view of the screen it left, kept inside what that screen's bars leave.

| Subject | Rule |
|---|---|
| Restore box | Goes with the window by the same offset: a maximized window moved and then restored comes back on the desktop or screen it was moved to, at its own size, never where it left |
| Maximized | Fitted to where it lands: the viewport of the screen there, less the bars, at the scale of the view that screen shows or rests at |
| Fullscreen | Covers where it lands, by the rules of fullscreen ([../windows/window-management.md](../windows/window-management.md)): over other windows there it takes a desktop of its own beside the landing, and the screen it landed on goes there. One already on a desktop of its own stays: that desktop is its place until it leaves fullscreen, and a hint says so |
| Board | It leaves the board it stood on, tiled or not, and joins the board of the desktop it lands on as a window dropped there does; a maximized or fullscreen window does not keep its slice reserved on the desktop it left |
| Dialogs | Its dialogs go with it, by the offset the window itself moved |
| Numbered desktop | `move-to-desktop-N` makes desktop N first when it does not exist, beside desktop 1 exactly as `desktop-N` does, and the view follows the window there |
| Screens | The cameras stay, and so does the focus; with no screen that way nothing happens |

### Scale

| Subject | Rule |
|---|---|
| Range | 25 % to 200 %; a new desktop starts at 100 %, one pinned from a free view at the view's zoom |
| Change | Super + 2-finger pinch on the desktop shown, while the pinch switch is on ([../input/gestures.md](../input/gestures.md)): pinching in scales down, spreading scales up, following the fingers |
| Keys and scroll | `zoom-in` and `zoom-out` (Super+Equal, Super+Minus) and Super+Ctrl with a scroll in the normal view step the desktop shown by 10 %, a step per scroll notch, scrolling up zooming in; they land on the pinch's settle steps and stop at the range. A free view is pinned as a desktop first, as a Super pinch does; a held key steps the desktop the camera is easing to ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)) |
| Frame | Resizes around its centre, which no zoom moves, so the desktop keeps filling the screen and is back where it began at 100 %; its windows stay where they are on the canvas, at their size |
| Settling | Released, the scale settles on the nearest 5 % step, catching at 100 %; a key step or a scroll step ends there too, the camera easing to the new scale and a hint naming it |
| Windows | Shown at the scale and fully usable, and never told it: their size, layout and rendering stay as they are, and the compositor scales what they drew ([../render/hidpi.md](../render/hidpi.md)) |
| Tiled and maximized windows | A scale change never re-lays them out: a tiled board keeps its boxes and a maximized window its size, both scaled with the picture. The next join, or the next maximize, fills the frame at the scale it has then |
| Reset | Super+0 returns the desktop shown to 100 %, `0` in the overview the target desktop ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md), [overview.md](overview.md)); the camera eases with it, and a hint names it like a settled pinch |
| Shown | The overview's tab names a scale other than 100 % |

### Tiling

A switch per desktop, off on a new desktop: the Tile switch on the
desktop's tab, `t` in the overview, Super+T in the normal view, or a
3-finger spread ([overview.md](overview.md),
[../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)).

| Subject | Rule |
|---|---|
| On | The desktop's windows join its board of slices inside the area not covered by bars, each sized to its slice's box with gaps (a compile-time constant in `src/core/config.h`), in reading order of where they stood: the first takes the whole board, the next halves it, further ones halve the largest held slice, the halved holder keeping the left or top half. A modal dialog never joins, nor a window its client places: they float however tiling reaches them — switched on, a window opened or dropped there, a desktop combined in ([../windows/window-management.md](../windows/window-management.md)) |
| Kept | While on, a join never moves the windows already on the board: a new window takes the largest free slice, or halves the largest held one; a close leaves its slice free for the next taker; a change of the desktop's scale never re-places anything ([Scale](#scale)) |
| Stepping | Super+arrows move the focused window's slice Windows-snap style: the far half becomes the whole, the whole the near half, the near half stays; the other axis keeps its span. A growth covers neighbours: each is pushed into the largest free slice, or a held slice halves for it; a push with nowhere to go leaves the whole step untaken |
| Held | The board holds the windows it tiled, wherever a zoom puts the frame's edges, until one leaves it: moved out, closed, or tiling switched off. Maximize and fullscreen keep the window's slice reserved while they last; minimize remembers it while the window is away, its space free for takers |
| New windows | A window opened while the desktop is shown joins the tiling |
| Moving a tiled window | Dropped onto another window's slice they swap slices; dropped on free board space it takes the largest free slice under the drop; dropped outside the desktop, it leaves the board |
| Maximize, fullscreen | Take the window out of the layout while in that state, its slice reserved; leaving the state returns it to that slice. A window already in that state when tiling switches on gets no slice |
| Frame | A tiled desktop keeps its windows tiled inside its frame wherever the frame goes: the one case where a frame carries windows |
| Off | Windows stay where the board left them and are told they are no longer tiled; boards and remembered slices are dropped with it |

The per-window tiling contract is
[../windows/window-management.md](../windows/window-management.md)'s.

## Error states, corner cases

- **A window straddling a frame edge**: the centre decides, nothing
  else.
- **Abandoning the desktop a window sits on**: the window does not
  move; it simply belongs to no desktop until a frame covers its
  centre again.
- **Combining with no other desktop**: nothing to combine; the gesture
  is ignored.
- **Switching tiling on for an empty desktop**: the switch is on; the
  first window opened there fills the area.
- **Combining into a tiled desktop**: the incoming windows join its board by the new-window rule;
  combining a tiled desktop into an untiled one leaves the windows where
  the translation puts them, no longer tiled.
- **Abandoning a tiled desktop**: its windows stay where they are, no
  longer tiled.
- **A window on a desktop above 100 %** looks soft: the compositor
  enlarges what it drew. Super+0 returns the desktop to 100 %, where
  windows are drawn one to one ([../render/hidpi.md](../render/hidpi.md)).
- **Zooming in past a window's centre**: the frame shrinks around its
  centre, and a window whose centre it leaves belongs to no desktop until
  the frame covers it again, unless the desktop's board holds it; nothing
  about the window changes.
- **Windows overlapping after a combine or a frame move**: allowed;
  stacking and focus rules apply
  ([../windows/window-management.md](../windows/window-management.md)).

## Cross-links

- [infinite-canvas.md](infinite-canvas.md), [overview.md](overview.md),
  [../input/gestures.md](../input/gestures.md),
  [../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md),
  [../windows/window-management.md](../windows/window-management.md),
  [../platform/outputs.md](../platform/outputs.md).
