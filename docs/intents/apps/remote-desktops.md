# Remote desktops

> Owns other machines on the canvas: the remote desktop accounts and the
> settings page that keeps them, a remote session and the two ways it shows a
> machine, how a Mac and a Windows machine are reached, the keys, the
> clipboard and the passwords. The settings window around the page is
> [../shell/settings.md](../shell/settings.md)'s; a remote window on the
> canvas is a window like any other
> ([../windows/window-management.md](../windows/window-management.md)).

## Requirement

The settings window keeps remote desktop accounts, for Macs and Windows
machines, on its Remote page: each is added, edited, removed, tested and
connected there. A connected account brings the machine's windows onto the
canvas one by one, each a window of its own that moves, tiles, minimizes and
sits on desktops like any other. An account can instead show the machine's
screen as one window, opened fullscreen on a desktop of its own, and a
session that cannot read the machine's window list shows it that way. A Mac
is served by its built-in services alone: Screen Sharing carries the picture
and the input, and Remote Login the window list and the clipboard. Nothing is
installed on it, and nothing of a session's stays running there once the
session ends. A Windows machine is reached over RDP through FreeRDP.

## Design considerations

- **A remote session is a client of its own.** `wayland-canvas-remote` runs
  one process per connected account, an ordinary Wayland client whose windows
  are xdg-shell toplevels. Placement, title bars, desktops, tiling, the
  switcher, the app bar and capture treat them as every other window, and the
  compositor has no path of its own for them. The remote protocols' decoders,
  fed by the network, run in that process alone, never in the compositor or
  the shell, and a session that fails takes nothing else with it.
- **A session outlives the shell.** The page starts it detached: a shell
  reload re-creates every plugin and leaves the session connected, and the
  page shows its state again.
- **A screen protocol carries screens, not windows.** Screen Sharing sends the
  Mac's composed screen, and nothing in it says where a window ends. The
  windows come from the Mac's own window list (each window's id, app, title,
  bounds and place in the stack), read over Remote Login with the scripting
  macOS ships, and the session cuts each one out of the screen. The screen
  shows a window only where nothing covers it, so a covered part keeps what it
  last showed, and a window that takes a click or the keyboard is brought to
  the front on the Mac first: the input lands on it, and it is whole and live
  again. That is the ceiling of the built-in services: a window whole and live
  while covered would need a program of ours running on the Mac, and none
  runs there. RDP's RemoteApp sends the windows themselves and needs none of
  this.
- **The remote system draws its own frames.** A window cut from a Mac's
  screen, like a RemoteApp window, carries the title bar its system drew; the
  session negotiates no decoration for it, so that bar is its only one
  ([../windows/title-bars.md](../windows/title-bars.md)). The screen as one
  window has no frame of the remote's and takes the compositor's title bar.
- **Passwords stay in the keyring.** The accounts file names the machine, the
  user and the options. Each password is kept by the Secret Service, the
  keyring a graphical login starts
  ([../workspace/session-services.md](../workspace/session-services.md)): the
  page stores it, the session reads it, and it is never written to a file, a
  command line or the environment.
- **Through SSH by default.** Apple's login protects the password, not the
  session: after it, keys and picture travel in the clear. A session
  therefore reaches Screen Sharing through Remote Login, which carries it
  encrypted; an account on a trusted network may connect directly, and the
  page says what that gives up.
- **The page is the plugin's.** `canvas.remote` contributes the Remote page
  to the settings window, which knows nothing of accounts
  ([../shell/settings.md](../shell/settings.md)).

## Behavior

### Accounts

| Field | Holds |
|---|---|
| Name | What the page and the notifications call the machine |
| System | macOS or Windows |
| Address | The machine's host name or address, with a port where it is not the protocol's own |
| User | The account to log in as; on a Mac, a macOS account, through Apple's own login |
| Password | Kept in the keyring under the account |
| Windows | One by one, or one screen |
| Connection | Through Remote Login, the default, or directly to Screen Sharing |
| Keys | The local keys that type the Mac's Command, Option and Control ([Keys](#keys)) |
| Clipboard | Shared or not |

The accounts are `accounts.json` in the plugin's storage
([../shell/plugins.md](../shell/plugins.md)); a hand edit shows on the page
while it is open.

### The Remote page

| Part | Rule |
|---|---|
| List | A row per account: its name, system and address, its state (not connected, connecting, connected, or why its last session ended), and Connect or Disconnect |
| Add, edit | The fields above; saving writes the file and the keyring together |
| Remove | Takes the account from the file and its password from the keyring, disconnecting it first |
| Test | Runs the session's check against the machine and lists each part — for a Mac the address reached, the login, Remote Login, the window list, window titles and bringing a window to the front — with what to change on the machine for each that fails |

The `canvas.remote/connect` action, given the account's id, connects from
anywhere a plugin action runs, a chord in `[actions]` among them
([../input/config-file.md](../input/config-file.md)).

### A session

| Subject | Rule |
|---|---|
| One per account | Connecting an account that is connected starts nothing |
| Start | Connect on the page, or the action; the row says connecting until the first picture |
| End | Disconnect, the last of its windows closed, the machine ending it, the connection dropping, or the compositor going: its windows close and the row says why |
| Failure | A session that cannot connect, or loses its connection, says why on its row and in a notification |
| Connection | A Mac is reached through one SSH connection, with the user's own keys and config and never a question asked, that carries the way to Screen Sharing and the commands the session runs; an account set to connect directly reaches Screen Sharing on its own and keeps Remote Login for the commands where it answers |
| Quiet ends | Disconnect and closing the screen's window end a session without a notification: the row says it was disconnected, or that the window was closed |
| Nothing left behind | However a session ends, the SSH connection and every command on it end with it |
| At login | A session reconnects when the restore at login waits for its window: the shell connects it once, as Connect does ([At login](#at-login)) |

### At login

A login that brings the session back
([../workspace/restore-at-login.md](../workspace/restore-at-login.md)) brings
back what a remote session had on the canvas too, though no desktop entry can
reopen one:

| Subject | Rule |
|---|---|
| Reconnect | While a restore lasts and the compositor's state says it waits for a window of an account (an app key `wayland-canvas-remote.<account id>`, or one that begins with it and a dot), `canvas.remote` connects that account, once, when it exists and is not connected. It does so from the shell's start, whether or not the settings window is open; a shell that starts or reloads after the restore ended connects nothing |
| Choice | Only what the Session page's choice reopens reconnects: with `off`, or a login that reopens no windows, no restore waits and nothing connects |
| Session | Each account has one session of xdg-session-management-v1, whose id the program keeps in `$XDG_STATE_HOME/wayland-canvas-remote/<account id>.session` (`~/.local/state` when it is unset or not absolute): made at the account's first connect, asked for at every connect after |
| Names | Each window is named in its account's session, so a restore places it: the screen as one window is `screen`, a window one by one is `<bundle id>:<Mac window id>` (an app with no bundle id: its slug, as in its app id), and the menu bar is `menubar`. A window is named before its first commit, which is when a restore places it |
| Place | A window that takes its saved place is placed as any restored window is ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)), each Mac window at its own box whatever the machine now titles it; a window the machine opened since has no name the session knows and opens as any new window. A connection that fails or comes after the restore's wait leaves its windows to open as new windows |

### Windows one by one

| Subject | Rule |
|---|---|
| Which | Each of the machine's ordinary windows is a window on the canvas, and its menus and tooltips open as popups of it; a Mac's menu bar is a window of its own, so every app's menus stay reachable, and its Dock is left out |
| Title | The remote window's title, else its app's name |
| Icon | The remote app's own icon, in the app bar and the switcher, read from the Mac over Remote Login, drawn by the Mac in memory with no file written there; an app is asked once per session, and what was read is kept per account so the next connect shows the icons it has without asking the Mac |
| Opening | As any new window ([../windows/window-management.md](../windows/window-management.md)) |
| Size | The remote window's, at the remote screen's density: a Retina Mac's windows are drawn one to one at 100 % on a 2x screen |
| Following | A window that opens, closes, resizes or is retitled on the machine does the same on the canvas |
| Off screen | A window the machine takes off its screen (a Mac's minimized to the Dock, its app hidden, or on another Space) is minimized on the canvas and keeps the last picture it had, since the machine's screen shows none of it. A window the machine's window list drops closes, off screen or not |
| Back | A window that is back on the machine's screen on its own is shown on the canvas again, with nothing asked of the machine. A window restored on the canvas is restored on the machine and brought to the front there, and is shown once the machine lists it on its screen; a machine that refuses, or that does not show it within a second, leaves it minimized on the canvas again |
| Moving | A move on the canvas moves nothing on the machine |
| Input | The pointer, the wheel and the keys of a window go to the machine: the pointer lands on the pixel of the machine's screen under it, the wheel as wheel buttons there, the keys as the symbols they type. A button going down or a key going down on a window that is not in front on the machine first asks the machine to bring it to the front, once, and the input waits for the window list to show it in front; what comes after it, from any window, queues behind it in order, and nothing is dropped or reordered. The wait ends when the list shows the window in front, when the machine refuses the raise or does not run it, after a second, or when a press or a key for another window that is not in front begins its own wait; the input then goes as it is. A window whose raise failed or never showed is not waited for again until it is in front or another window's wait begins, so a machine that cannot raise costs one wait. A move, a release, the wheel and a key coming up never raise. The menu bar's input goes straight through, in order with the rest, with no raise |
| Pointer image | Over a Mac's window the pointer is the Mac's own pointer image, its tip at the pointer, at the screen's density: a Retina Mac's arrow is drawn one to one on a 2x screen. Over any other window it is that window's |
| Covered | On a Mac, a part another window covers keeps what it last showed until its window comes to the front |
| List lag | The screen shows a window opening or moving before the window list says so. What the screen drew meanwhile into the windows below is taken back when the list arrives, within a second or two of the drawing: a window the list says is covered shows what it showed before |
| Frame | A window is drawn as the machine drew it, with no title bar or border of the compositor's; its menu bar is the strip across the machine's screen |
| Other outputs | A window is drawn the same on every output whose camera looks at it |
| Row | The row says connected after the first picture, whichever way the session shows the machine, and names the reason when the screen is shown as one window for want of the list |
| Closing | Closing a window on the canvas presses its close button on the machine, and the window stays until the machine's window list drops it. A machine that refuses sends a notification that names the account and the window and gives the machine's reason; for want of Accessibility it gives the steps the check gives. The menu bar cannot be closed: closing it does nothing |
| Resizing | A size the compositor gives a window other than its own is the size asked of the machine's window, in points. One request is in flight per window and the latest waits behind it, so a drag asks the machine for its sizes one after another and ends on the last. The window takes the size the machine's list reports. A machine that refuses a size returns the window to the machine's size, with no notification, and the size is not asked again while the compositor repeats it, as it does when the focus moves. The menu bar is not resized |
| Popups | A menu or a tooltip the machine lists is a popup of the frontmost window of its app, or of the menu bar when the app has no window of its own. It is drawn from the machine's screen as a window is, opens where the machine put it relative to what it hangs on, and closes when the machine stops listing it. One that moves or resizes on the machine opens again at its new place |
| Popup chain | The first popup of a window hangs on the window and each next on the one before it, in the order the machine lists them back to front, so a submenu hangs on its menu and a tooltip on the menu it points at. A popup opens once what it hangs on is placed; the popups of a window close from the top down, and before the window itself closes or the session ends |
| Popup grab | A menu opens under the grab of the press that came a moment before it, so a press on another client's window ends it, as it ends any popup ([../windows/window-management.md](../windows/window-management.md)); a menu that opens with no press before it takes no grab. A tooltip never grabs |
| Popup ended | A popup the compositor ends is not opened again while the machine still lists it, nor are the popups above it; once the machine has stopped listing it and lists it again, it opens as a new one |
| Popup input | The pointer, the wheel and the keys of a popup go to the machine at the pixels it shows, with no raise: a popup belongs to the window of the press that opened it |

### One screen

| Subject | Rule |
|---|---|
| Window | The machine's screen as one window, with the compositor's title bar |
| Opening | The screen opens as a window and then goes fullscreen, so the compositor's rule for an open window going fullscreen applies ([../windows/window-management.md](../windows/window-management.md)): a desktop of its own when the desktop it opens on holds other windows, in place when it is alone; leaving fullscreen leaves a window like any other |
| Size | The screen scaled to the window, keeping its shape; at the screen's own size and density it is drawn one to one |
| Pointer image | Over the screen's window the pointer is the Mac's own pointer image, its tip at the pointer, at the screen's density |

### Keys

| Subject | Rule |
|---|---|
| Typing | A key goes to the machine as the symbol it types here |
| A Mac's modifiers | The account's Keys option: Alt is Command, the default, lies them as a Mac keyboard does (Ctrl is Control, Alt is Command, Right Alt is Option); Ctrl is Command lies them for a PC habit (Ctrl is Command, Alt is Option, Right Alt is Control). Super stays the compositor's either way |
| Copy and paste | Super+C and Super+V copy and paste in a Mac's window as in any other: the session turns the keys they send, Ctrl+Insert and Shift+Insert, into Command+C and Command+V ([../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md)) |

### Clipboard

While a remote window has the keyboard and its account shares the clipboard,
text copied here is on the machine's clipboard, and text copied there is on
the clipboard here.

### Reaching a Mac

| Part | Built into macOS | Gives |
|---|---|---|
| Screen Sharing | The VNC server | The picture and the input; Apple's login with a macOS account's name and password |
| Remote Login | The SSH server, logged into with the user's own SSH keys and config | The encrypted connection to Screen Sharing, unless the account connects directly; the window list, bringing windows to the front, the clipboard, the apps' icons |
| Screen Recording, granted to Remote Login | A privacy grant, to `/usr/libexec/sshd-keygen-wrapper`, the program macOS credits SSH logins to | The windows' titles |
| Accessibility, granted to Remote Login | A privacy grant, to the same program | Raising, resizing and closing windows |

### Reaching a Windows machine

| Subject | Rule |
|---|---|
| Protocol | RDP through FreeRDP, logging in with the account's name and password |
| One by one | RemoteApp: Windows sends each window with its own frame; the machine must allow RemoteApp |
| One screen | The Windows desktop, sized to the window it shows in |

### The check

`wayland-canvas-remote check <account id>` is what the page's Test runs. It
tries the parts below in order, prints one line for each as it ends, and exits
0 when every part passed. Each part that fails says what it found and exactly
what to change on the machine. A part that needs one that failed is listed as
not checked, naming that part.

| Part | Passes when | When it fails, the fix is |
|---|---|---|
| Address | The address is a host that is not this machine and answers on Remote Login's port, or on Screen Sharing's for a direct account | Write the Mac's own IP address, or switch the Mac on, wake it and put it on this network, and turn the service on in System Settings > General > Sharing |
| Login | Apple's login accepts the account's name and the keyring's password, through the SSH connection or directly | A refused login names both causes, a wrong password and an account Screen Sharing does not let in, with the steps for each; no password in the keyring, or no keyring, says what the keyring needs |
| Remote Login | A command over the SSH connection answers with the macOS version | Turn on Remote Login, allow the user and install this machine's key; for a direct account it also says what is lost without it, the window list and the clipboard |
| Window list | The Mac's window-list script prints a list; the line says how many windows it holds | A locked Mac, a refused script and a list that cannot be read each have their own text |
| Titles | An ordinary window has a title | Grant Screen Recording to `/usr/libexec/sshd-keygen-wrapper` in Privacy & Security, with the steps to add it |
| Raise | The frontmost window is brought to the front, which changes nothing on the Mac | Grant Accessibility to the same program |

A Windows account's check says it covers macOS only. A check never disturbs
a connected session of the account, and however it ends, it leaves no
process and no SSH connection behind.

## Error states, corner cases

- **A refused login**: a Mac gives no reason, so the row says the login was
  refused: a wrong password, or an account Screen Sharing (or Remote
  Management, where that is on) does not let in.
- **An unreachable machine**: the row names the address and what failed.
- **An address that is this machine**: a host whose every address is a
  loopback or this machine's own is never taken for the Mac: the session
  ends, the row names the address and says to use the Mac's IP address.
- **Remote Login refused**: the row says so, with the words ssh gave. A
  direct account still connects, with no clipboard, and its row says why once
  it is connected.
- **A connection that drops**: the row names the address and says the
  connection dropped; a session that was never up says what failed instead.
- **No window list** (Remote Login refused, off for a direct account, or the
  list unreadable): a session set to one by one shows the screen as one
  window, and the row says why. A line of the list that cannot be read, or the
  script ending while the session lasts, does the same: the windows close, the
  screen opens as one window and the session stays connected. Where only the
  Mac's desktop session can read the list, an account whose switch allows it
  (off by default) reads it there through `sudo` with the account's password.
- **No keyring** (no Secret Service, or one that refuses): the page keeps no
  password and says so.
- **The Mac locked or at its login window**: there are no windows to list; the
  screen shows as one window until the Mac is unlocked, and then the windows
  come back one by one.
- **The Mac's own screen** shows everything the session does: Screen Sharing
  shares the physical displays.
- **The compositor going**: every session ends with its Wayland connection.
- **A shell reload while connecting**: the session connects anyway, and the
  page shows its state once it is back.

## Out of scope

Sound, file transfer, drag and drop between the machines, printers, waking a
sleeping machine, Apple's High Performance screen sharing, Linux machines as
remotes, and any program installed or left running on a Mac. An addition
keeps a remote window an ordinary window of the session's client.

## Cross-links

- [../shell/settings.md](../shell/settings.md),
  [../shell/plugins.md](../shell/plugins.md) — the window and the plugin model
  the page lives in.
- [../windows/window-management.md](../windows/window-management.md),
  [../windows/title-bars.md](../windows/title-bars.md) — remote windows as
  windows.
- [../workspace/session-services.md](../workspace/session-services.md) — the
  keyring.
- [../input/keyboard-and-pointer.md](../input/keyboard-and-pointer.md) —
  Super+C and Super+V.
- [../platform/ipc.md](../platform/ipc.md) — `action.run`, which a connect
  chord goes through.
