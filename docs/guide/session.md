# The session

What a login brings up beside the compositor itself: the lock screen,
notifications, the password dialog, the night light, X11 apps and the session
services; and what it brings back from the session before.

A login — picked at the display manager, or started from a TTY — brings up
what a graphical session needs:

| Part | What you get |
|---|---|
| Lock screen | Super+L, `loginctl lock-session`, suspend (the lock is drawn before the machine sleeps) and an idle timeout of 5 minutes, which the Session tab changes. The password is your own, checked through PAM against the service file the package installs. While locked, only the lock is on screen — in a screenshot and a shared screen too — and an idle inhibitor (a video player) holds the idle lock off |
| Screens off | The screens turn off after 10 minutes without input (the Session tab changes it, or `off`), a minute after the last input while locked, and wake at any input with the mode they had. A video player's idle inhibitor holds them on; `wlopm` and swayidle's dpms commands work too, and input does not turn back on what they turned off. Closing the lid with another screen connected turns the laptop's own panel off and takes it out of the layout until the lid opens; with no other screen the machine suspends as logind says |
| Screen settings | `wlr-randr`, `kanshi` and `wdisplays` set each screen's mode, scale, rotation, position and on/off while the session runs. A screen turned off this way leaves the canvas's layout, like the laptop panel under a closed lid, until it is turned on; the last screen cannot be turned off. Changing a screen's scale or position moves no window and no desktop |
| Notifications | Popups top-right with their actions, a bell in the bar with the history behind it, and a silence switch. Super+N dismisses the newest, Super+Shift+N all of them. Another notification daemon (mako, dunst) can serve the session instead by taking the bus name first |
| Password dialog | An app that asks for administrator rights (`pkexec`, a package manager) gets a dialog in the session; it holds the keyboard while it is open. A session that already has a polkit agent keeps it |
| Night light | A switch and a colour temperature, in the brightness panel and the Session tab, toggled with Super+Ctrl+N. It rides the output's gamma ramp, so a screenshot stays in true colours; wlsunset and gammastep work through the gamma-control protocol and take over while they run |
| X11 applications | Applications that speak only X11 run through Xwayland, which starts with the first of them. Their windows are windows like any other: title bar, desktop, overview, resizing by an edge, by Super+right-drag or at the app's own request, maximize, minimize, fullscreen, and a close button that asks them to close. Their menus and tooltips appear where the app puts them, and the clipboard works both ways with wayland apps |
| Ending the session | Super+Shift+E (or Ctrl+Alt+Backspace) asks first: pressed again within a few seconds it asks every window to close — apps can still ask to save — and the session ends once none is left; windows still open are counted in a hint and one more press ends it anyway. The power panel's Log out does the same after its own confirmation, which carries the switch "Reopen these windows next time" ([Restore at login](#restore-at-login)); Restart and Power off ask there as well, and a command that fails says why in its row |
| Session services | `wayland-canvas-session.target` is started once the compositor has handed its display to systemd, so `graphical-session.target` units and the XDG autostart entries come up with the session and stop with it |
| Restore at login | The next login brings back the session the last one ended with: the desktops, each screen's view and the apps, reopened, each window back where it was ([below](#restore-at-login)) |

## Restore at login

A login can bring back the desktops with their scale and tiling, each screen's
view and the apps, reopened, each window back in its place on the canvas at its
size and in its state: maximized, fullscreen, minimized or in its tiled slice.
The Session tab's "When I log in" chooses what comes back; in `canvas.conf` it
is `restore` under `[session]`.

| Choice | `restore` | A login |
|---|---|---|
| Reopen what was open when I logged out | `logout`, the default | Brings back the state the last session ended with |
| Open my saved session | `saved` | Brings back the session saved last with Save now |
| Reopen nothing | `off` | Reopens no app: the canvas starts fresh with desktop 1 alone, as at a first start |

**Save now**, beside the saved choice, saves the desktops, views and windows as
they are. The time of the last save shows under the choice, or a line says that
nothing was saved yet. The saved session changes only when Save now is pressed;
`wayland-canvas msg session.save` does the same from a script. While a login is
still bringing windows back, Save now answers that the session is being
restored and saves nothing: it would save the canvas without them.

**At log out**, the power panel's Log out question carries a switch, "Reopen
these windows next time", on when the choice is `logout`. It decides the next
login alone: on, that login brings back the state at this logout whatever the
choice is; off, it brings back the saved session when that is the choice and
reopens no app otherwise. The logins after it follow the choice again.
Super+Shift+E asks no question and leaves the choice to decide, as does a Log
out question that could not read the settings, which shows no switch; a script
sets the switch with `wayland-canvas msg logout '{"reopen": true}'` (or `false`).

| Part | What comes back |
|---|---|
| Desktops | Each one's number, scale, tiling and board, before any window opens, so a window lands on the desktop and in the slice it left |
| Screens | Each screen's view, by the screen's name when it comes up. A screen that is not plugged in is skipped, and the desktops and windows it showed stay on the canvas where they were |
| Apps | Each app that had a window open, started from the desktop entry its app id names, the way the launcher starts it: no file arguments, in a terminal where the entry asks for one. An app an autostart entry starts is not started again, and an app with no desktop entry is not started |
| Windows | Each at its canvas box, size and state, in its stacking order, the focus on the window that had it. An app that speaks xdg-session-management-v1 gets each window back by the name it gave it; every other app's windows are matched to their places by the app they belong to |

What is inside an app, its documents, tabs and terminal commands, comes back
when the app restores it itself. An app that cannot be reopened, or opens fewer
windows than it had, loses only its own places; the other apps come back.

The state is kept current while the session runs, written after a change at
most once every few seconds, and saved again before any window is asked to
close at log out. A shutdown or restart from anywhere (the power panel,
`systemctl`, the power button) saves first as well. From then on it is frozen,
so windows closing as the session ends change nothing, and a crash or a power
cut loses only the last few seconds.

| File in `$XDG_STATE_HOME/wayland-canvas/` (`~/.local/state/wayland-canvas/`) | Holds |
|---|---|
| `session.json` | The state the last session ended with |
| `saved-session.json` | The session saved with Save now |
| `app-sessions.json` | The names apps that speak xdg-session-management-v1 gave their windows, kept across logins up to a bound, the oldest dropped first |

Each is written whole and renamed into place, so a crash while writing leaves
the last good file, and the write at log out and Save now reach the disk before
they are done, so a power cut loses only the last few seconds of what was kept
current. A file that cannot be read is set aside beside itself, a log line
names it, and the login starts without it.

## Nested and headless runs

A nested or headless run leaves all of this to the session that owns it: no
session services are started, no logind session is watched, and nothing is
saved or restored, so the files above stay the login's.

## See also

[Screenshots and screen sharing](capture.md) for how the portal behaves in a
nested run, and [Protocols and limitations](compatibility.md) for what the
session leans on.
