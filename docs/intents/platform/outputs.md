# Outputs

> Owns outputs, the layout, hotplug and the usable area. What a camera
> is belongs to [../canvas/infinite-canvas.md](../canvas/infinite-canvas.md);
> what scale an output takes, to [../render/hidpi.md](../render/hidpi.md).

## Requirement

An output is one display showing the shared canvas through its own
camera. Outputs come and go at the plug; windows and desktops never
move because of it — they live on the canvas, not on any output.

## Behavior

| Subject | Rule |
|---|---|
| Camera | each output owns one camera (a centre on the canvas plus a zoom) and is in one mode at a time: normal or overview ([../canvas/infinite-canvas.md](../canvas/infinite-canvas.md), [../canvas/overview.md](../canvas/overview.md)) |
| Layout | outputs are arranged in a global layout; the pointer position is measured in layout coordinates, and each output knows its own layout position |
| Neighbours | the screen "that way" from another is the layout's adjacent output in that direction, of several the one nearest to where the window stands; none that way, nothing. The move-to-screen keys use it ([../canvas/desktops.md](../canvas/desktops.md)) |
| Membership | nothing about a window is per-output: a window lives at a canvas position and is shown by whichever outputs' viewports cover it |
| Desktop 1 | the first output creates Desktop 1 at its initial view, unless a login brings the last session's desktops back ([../canvas/desktops.md](../canvas/desktops.md)) |
| A screen of its own | an output whose view holds no desktop when it comes up, at startup or plugged in later, gets one there: the smallest unused number, at the output's layout box ([../canvas/desktops.md](../canvas/desktops.md)) |
| View at a login | a login that brings the last session back gives each screen the view it had, found by the output's name, as the screen comes up, at startup or plugged in later, and once per name; a screen with no saved view starts as a new one; the view of a screen that does not come up is skipped, and its desktops stay on the canvas ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)) |
| Power | an output is on unless some reason holds it off; the reasons are separate bits with one owner each, so none overrides another (below) |
| Configuration | a client that configures outputs (`wlr-randr`, `kanshi`, `wdisplays`) sets each output's mode, scale, transform, position and on/off at run time; it goes through the same owner as power (below) |
| Usable area | a screen-sized box inset by that output's layer surfaces' exclusive zones; maximized windows, tiled windows and new windows keep inside it ([../windows/window-management.md](../windows/window-management.md)) |

## Power

An output turns off with `wlr_output_state_set_enabled(false)` and on
again with the mode it had. An off output stays in the layout (except for
the lid), keeps its camera, and nothing renders for it: no frame is drawn,
no frame callback fires and no frame is scheduled. A screencopy of it fails
cleanly, so grim exits instead of waiting for a frame that never comes. The
compositor's own pending work (the head-of-frame settling above) still
runs from an off output's frame event. One place, `Output::set_off`,
commits an output's power, so a protocol that configures outputs drives the
same path.

| Reason | Set by | Cleared by |
|---|---|---|
| idle | every output, when `screen-off-idle` of idleness has passed (10 minutes by default, `off` for never); while the session is locked, a minute (a constant in `config.h`) after the last input | any input, a screen plugged in, or a client's wake-up |
| client | `wlr-output-power-management-v1` set_mode off (wlopm, swayidle's dpms commands) | a client's set_mode on |
| lid | the closed lid, for the built-in panel (below) | the lid opening |
| config | a configuration that disables the output (below) | a configuration that enables it |

- Input ends only the idle reason: a client's off holds until a client turns
  the output on, the closed lid's off until the lid opens, and a
  configuration's off until a configuration enables the output. A client's
  on is a wake-up and also ends the idle reason.
- An idle inhibitor (a video player) holds the idle reason off: the
  countdown stands down while one is alive and runs again when it is gone.
  A client's own off is not an idle matter and an inhibitor does not stop it.
- The countdown is the one the idle lock uses ([../shell/lock.md](../shell/lock.md));
  the two run side by side, each from its own setting.

### The lid

logind's `LidClosed` (the Manager's property on the system bus,
`PropertiesChanged`) is watched beside the lock and sleep triggers.

| Lid | Rule |
|---|---|
| Closed, another output is on | the built-in panel (connector eDP, LVDS, DSI) turns off and leaves the layout, so the pointer cannot wander onto it and no canvas is shown on it; the other outputs keep their places |
| Opened | the panel comes back on where it was; the layout never holds no output while it does |
| Closed, no other output | nothing: logind suspends the machine per `HandleLidSwitch` |
| A screen plugged in or unplugged | which panels the closed lid parks is decided again |

The sleep delay the lock takes at every wake is asked of logind without
waiting for the answer, so a slow logind never stops the event loop.

### Configuring outputs

`wlr-output-management-v1` tells every client that watches the outputs'
state and applies what it asks for. The state is the compositor's: what is
told is read from the outputs after every change (a plug, a mode, the
power, the layout), once however many changes came together, and what is
asked for goes through `Output`, the one owner of an output's power and
mode, never around it.

| Subject | Rule |
|---|---|
| Told | per output: name, mode, scale, transform, position, adaptive sync, and enabled. An output is enabled while no reason holds it off, so a screen dark for the idle policy, a client or the lid is told as disabled |
| A head applied | its mode (listed or custom), scale, transform and adaptive sync in one commit, then its position; an output it does not name keeps its state |
| Disabled | the output goes off for the config reason and leaves the layout, like the closed lid's panel: the pointer cannot reach it, and it keeps its place to return to |
| Enabled | ends the config and the idle reasons and puts the output back in the layout at the position asked; the client's and the lid's reasons stay, and an output they keep dark keeps its mode, scale and transform (only its position is taken) |
| A disabled head for an output already off | changes nothing, so a client that sends back the state it was told disturbs no power reason |
| Refused | a configuration that would leave no output in the layout, or one the backend cannot take, is answered as failed and changes nothing; a test is answered the same way and applies nothing |
| The canvas | a new position, scale or mode moves no camera and no desktop: desktops keep their boxes on the canvas, and an output shows what its camera looks at |

## Error states, corner cases

- Hotplug adds and removes outputs at runtime; the layout changes, and
  windows and desktops stay exactly where they are on the canvas.
- A layer surface's output going away leaves the surface without an
  output; code that walks layer surfaces tolerates that
  ([protocols.md](protocols.md)).
- An output unplugged mid-gesture ends what depended on it, once, before
  it is destroyed: every touch contact and pen ends as if lifted, a pointer
  grab or a touchpad gesture on it is dropped, and the compositor's own UIs
  on it close. A swipe, pinch or hold forwarded to a client on it is ended
  for that client as cancelled, while the client still has the focus, and
  none of the rest of the gesture reaches it. The rest of the gesture
  changes nothing on the outputs left. A plugin's surface on the plane goes to another output; the
  output's own layer surfaces go with it.
- What the events since the last frame left pending (a window back from
  fullscreen, which outputs show which window, the control socket's
  events, the pointer's focus, X's picture of the canvas) is settled at the
  head of an output's frame, before it draws, by whichever output's frame
  comes first: not one output's own business, and not tied to a first
  output that may be off or idle while another animates.
- At most 32 outputs run at once, one bit each of a window's output mask,
  the lowest free one; a 33rd is ignored and logged.

## Cross-links

- [wlroots.md](wlroots.md), [protocols.md](protocols.md),
  [../canvas/infinite-canvas.md](../canvas/infinite-canvas.md),
  [../render/hidpi.md](../render/hidpi.md),
  [../render/rendering.md](../render/rendering.md).
