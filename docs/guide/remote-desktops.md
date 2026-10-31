# Remote desktops

A Mac's windows on the canvas: the accounts the Remote desktops panel
keeps, how a Mac is set up for them, the keys, and what a window cut from a
Mac's screen can and cannot show.

## What it is

The Remote desktops panel holds remote desktop accounts. A connected account
brings its machine onto the canvas the way its Windows field says:

| Windows | The canvas gets |
|---|---|
| One by one | Each window of the Mac as a window of its own, an ordinary one: it moves, tiles, minimizes and sits on desktops like any other |
| One screen | The Mac's screen as one fullscreen window, on a desktop of its own |

Windows one by one is experimental and off by default: turn on Experimental
Features for Remote on the Plugins page of Settings. An account set to it
connects with the screen as one window instead until then, since a window
the Mac covers with another renders black.
A Mac is served by its built-in Screen Sharing and Remote Login: nothing is
installed on it, and nothing of wayland-canvas's stays running there once a
session ends. The panel also offers Windows as a system, reached over RDP; the
rest of this page is about a Mac.

## The Remote desktops panel

The Remote desktops button on the overview toolbar, just before the settings
gear, opens the panel beside the toolbar; leaving the overview closes it. It
lists the accounts: a row each, with its name, its system and address, its
state and a Connect or Disconnect button. The state is not connected,
connecting, connected, or why the last session ended. Click a row to edit it;
Add opens an empty form.

| Field | Holds |
|---|---|
| Name | What the panel and the notifications call the machine |
| System | macOS or Windows |
| Address | The host name or address; `host:port` or `[v6]:port` for a port that is not the protocol's own: SSH 22 (the default connection), Screen Sharing 5900 (a direct one), RDP 3389 (Windows) |
| User | The account to log in as; on a Mac, a macOS account |
| Password | Kept in the keyring. Left empty on an existing account, it keeps the one stored |
| Windows | One by one (needs Experimental Features on, Plugins page), or One screen |
| Keys | Alt is Command, or Ctrl is Command ([Keys](#keys)) |
| Connection | SSH, or Direct ([below](#through-ssh-or-direct)) |
| Clipboard | Shared or not |
| Window list through `sudo` | A switch, off by default. On, the session runs `sudo` on the Mac with the account's password to read the window list in the Mac's desktop session. It is needed only where a plain SSH login cannot read the list |

| Button | Does |
|---|---|
| Save | Writes the account file and the password to the keyring together |
| Remove | Disconnects the account, then takes it from the file and its password from the keyring |
| Test | Saves pending edits, then checks the machine and lists each part: the address reached, the login, Remote Login, the window list, window titles, and bringing a window to the front. Each that fails says what to change on the Mac |

An account connects from anywhere a plugin action runs: `canvas.remote/connect`
takes the account's id.

```sh
wayland-canvas msg action.run '{"name":"canvas.remote/connect","args":{"id":"mac-mini"}}'
```

## Where it lives

The accounts are `accounts.json` in the plugin's storage,
`$XDG_STATE_HOME/wayland-canvas/plugins/canvas.remote/accounts.json` (under
`~/.local/state` by default). A hand edit shows in the panel while it is open.
Passwords are never in that file, on a command line or in the environment.

## Adding a Mac

1. On the Mac, in System Settings > General > Sharing, turn on Screen Sharing
   and choose who may share the screen: the account you will log in with, or
   all users. Turn on Remote Login and allow the account.
2. Install this machine's SSH key on the Mac: `ssh-copy-id user@address`.
   Remote Login is logged into with your own SSH keys and config, and a session
   never asks for an SSH password (`BatchMode`).
3. In the Remote desktops panel, Add, fill in the fields, Save, then Test.

When it fails:

- **A refused login**: a wrong password, or an account Screen Sharing (or
  Remote Management, where that is on) does not let in. A Mac gives no other
  reason.
- **An unreachable address**: the row names the address and what failed. The
  Mac's `.local` name can resolve to its loopback addresses, which lead back to
  this machine; use its IP address.

## Keeping the password

The password is kept by the Secret Service, the keyring a graphical login
starts (gnome-keyring or KWallet, for example). Without one, or with one that
refuses (a locked keyring), the panel says so and keeps no password anywhere.

## Through SSH or direct

After Apple's login, which protects the password, keys and picture travel in
the clear. The Connection field chooses how Screen Sharing is reached:

| Connection | Screen Sharing | Window list and clipboard |
|---|---|---|
| SSH, the default | Carried through Remote Login, encrypted | Over Remote Login |
| Direct | Straight to the Mac's Screen Sharing port, for a network you trust; the panel says what that gives up | Still over Remote Login where it is on, else the screen shows as one window |

## Two privacy grants on the Mac

macOS credits an SSH login to `/usr/libexec/sshd-keygen-wrapper`. Two things
need that program granted in System Settings > Privacy & Security:

| Grant | Gives |
|---|---|
| Screen Recording | The windows' titles; without it the app's name stands in for them |
| Accessibility | Raising, resizing and closing windows |

In each list, add the program with the + button; Cmd+Shift+G lets you type its
path. Test names which grant is missing.

## Keys

| Subject | Rule |
|---|---|
| Typing | A key goes to the Mac as the symbol it types here |
| Alt is Command, the default | Ctrl is Control, Alt is Command, Right Alt is Option |
| Ctrl is Command | Ctrl is Command, Alt is Option, Right Alt is Control |
| Super | Stays the compositor's either way |
| Copy and paste | Super+C and Super+V copy and paste in a Mac window as in any other: they send Ctrl+Insert and Shift+Insert, which the session turns into Command+C and Command+V ([Controls](controls.md)) |
| Clipboard | While a remote window has the keyboard and the account shares the clipboard, text copied here is on the Mac's clipboard and the other way round. Text only |

## What windows one by one can and cannot show

| Subject | Rule |
|---|---|
| Which | Each ordinary window of the Mac is a window here; its menus and tooltips open as popups of it. The Mac's menu bar is a window of its own, so every app's menus stay reachable; its Dock is left out |
| Title bar | The Mac's own: the session negotiates no decoration, so a window has the bar the Mac drew |
| Title, icon | The window's title, else its app's name, cut at 1000 bytes; the Mac app's own icon in the app bar and the switcher |
| Opening | As any new window |
| Size | The Mac window's, at the Mac screen's density: a Retina Mac's windows are drawn one to one at 100 % on a 2x screen |
| Following | A window that opens, closes, resizes or is retitled on the Mac does the same here |
| Moving | A move here moves nothing on the Mac |
| Resizing | Resizes the Mac's window where Accessibility is granted; else the window keeps the Mac's size |
| Input | A click or the keyboard on a window brings it to the front on the Mac first, and the input goes once it is there |
| Closing | Closing a window here closes it on the Mac, a minimized one or one of a hidden app too; a log out does not |

The ceiling is what a screen carries: the Mac's screen shows a window only where
nothing covers it, so a part another window covers keeps what it last showed
until that window comes to the front. A window whole and live while covered
would need a program running on the Mac, and none is. The Mac's own screen
shows everything the session does.

### When the screen is one window

| When | What shows |
|---|---|
| The account's Windows field is One screen | The Mac's screen as one window with the compositor's title bar, opened fullscreen on a desktop of its own, always, even on an empty desktop: the Mac's screen is another machine. It is scaled to the window, keeping its shape |
| The window list cannot be read | The screen as one window, and the row says why |
| The Mac is locked or at its login window | It has no windows to list: the screen shows as one window until it is unlocked, then the windows come back one by one |

## Ending a session

A session ends on Disconnect, when its last window is closed, when the Mac ends
it, when the connection drops, on a log out or when the compositor goes. Its
windows close and the row says why: a refused login, an unreachable address
named, SSH refused. A failed session also says so in a notification. A shell
reload leaves a connected session connected, and the row shows it again.

A log out leaves the Mac's windows as they are: it ends the session, and the
Mac keeps every window open. Closing a window here at any other time closes it
on the Mac.

## One session per account

An account that is connected cannot be connected again: connecting it starts
nothing.

## See also

[The shell and its plugins](shell.md) for the overview toolbar and how a
plugin adds a button to it, and [Gestures, mouse and keyboard](controls.md)
for Super+C and Super+V.
