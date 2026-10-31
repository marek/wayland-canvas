# Remote desktops on the canvas

Date: 2026-10-30 09:33 EDT

## Context

The canvas gains other machines' windows. When this plan is done:

- The settings window has a Remote page, contributed by a `canvas.remote`
  plugin, that keeps remote desktop accounts: each machine is added, edited,
  removed, tested and connected there, and its row says whether it is
  connected and, when a session ended, why.
- A connected Mac's windows are windows on the canvas, one by one: each moves,
  tiles, minimizes and sits on desktops like a local one. An account can
  instead show the Mac's screen as one window, fullscreen on a desktop of its
  own, and a session that cannot read the Mac's window list shows it that way.
- A Windows machine follows, over RDP through FreeRDP, its RemoteApp windows
  one by one, through the same page and the same window handling.

Requirements:

- A Mac is served by its built-in services alone: Screen Sharing (its VNC
  server) and Remote Login (its SSH server). Nothing is installed on it, and
  nothing of ours stays running there: a session runs the commands macOS
  ships over Remote Login only while it is connected.
- A remote window is an ordinary window: the compositor gains no path of its
  own for remote windows, and every window rule applies to them unchanged.
- Passwords are kept by the keyring (the Secret Service), never in a file, on
  a command line or in the environment.
- A session survives a shell reload.
- Every behaviour is proven against a stand-in Mac in the scenarios, and on a
  real Mac on screen.

Settled:

- macOS is built first, over Screen Sharing; Windows comes after, on FreeRDP.
- Windows one by one is the aim; the machine's screen as one window on a
  desktop of its own is the fallback, and an account's choice.
- Nothing of ours runs on a Mac: a covered window keeps its last picture until
  it comes to the front, and no agent is built to lift that.
- Restore at login comes first, in
  [2026-10-30-1010-restore-at-login.md](2026-10-30-1010-restore-at-login.md);
  a remote session takes part in it through a box below.
- Decided: SSH by default, with a direct connection allowed per account; the
  Mac's modifiers lie as on a Mac keyboard by default; a session's windows
  open as any new window; with windows one by one the Mac's menu bar is a
  window of its own and the Dock is left out; remote apps show the Mac's own
  icons.
- Decided: the RFB client is our own (Apache-2.0, on this machine alone),
  and Apple's own extensions to Screen Sharing come in a phase after the first
  build; the test Mac's Remote Login is granted Screen Recording and
  Accessibility; reaching the Mac's desktop session through `sudo` is a
  per-account switch, off by default.

Out of this plan: sound, file transfer, drag and drop between the machines,
printers, waking a sleeping machine, Apple's High Performance screen sharing,
and Linux machines as remotes.

The contract lives in
[apps/remote-desktops.md](../intents/apps/remote-desktops.md); the settings
window and the plugin model it extends are
[shell/settings.md](../intents/shell/settings.md) and
[shell/plugins.md](../intents/shell/plugins.md).

## Design

### What VNC gives, and what windows one by one need besides

Screen Sharing speaks RFB (VNC): one picture of the Mac's composed screen,
pointer and key events back, and Apple's own login (security type 30: the Mac
account's name and password). RFB has no notion of a window, and Apple's
extensions to it add displays, not windows. Windows one by one therefore need
the Mac's own window list, and the built-in way to read it from outside is
Remote Login:

| Need | Source, built into macOS |
|---|---|
| The picture, the pointer, the keys | Screen Sharing over RFB; a Retina screen arrives at its pixel size, twice its points |
| Each window's id, app, title, bounds and place in the stack; the displays | `CGWindowListCopyWindowInfo` through `osascript -l JavaScript` over Remote Login; titles need Screen Recording granted to the SSH side, else the app's name stands in |
| Bringing a window to the front, resizing and closing it | Accessibility (System Events) over Remote Login, granted to the SSH side once |
| The clipboard | `pbcopy` and `pbpaste` over Remote Login; RFB's cut text is uneven against macOS |
| Encryption | After Apple's login RFB 3.8 travels in the clear; the SSH connection carries it (`ssh -W`) unless the account connects directly |

The session cuts each window out of the screen at its bounds. The screen shows
a window only where nothing covers it, so a covered part keeps what it last
showed, and the session brings a window to the front on the Mac before a
click or the keyboard goes to it. That is the ceiling of the built-ins, and it
stays: a window whole and live while covered would need a program of ours
running on the Mac (ScreenCaptureKit captures one window whole, covered or
not), and nothing of ours runs there.

Whether a plain SSH session may read the window list at all is the first thing
a real Mac must answer: Apple documents that the call returns nothing outside
a GUI session. If a plain SSH session cannot, the measurement looks for a
built-in way to run the script in the user's GUI session from SSH
(`launchctl asuser` through `sudo`, for an admin account); with none, a Mac
shows as one screen.

### The pieces

```
 settings window ─ Remote page (canvas.remote)
      │   accounts.json in the plugin's storage, passwords in the keyring
      │   Connect: Quickshell.execDetached, one process per account
      ▼
 wayland-canvas-remote <account>             an ordinary Wayland client
      ├─ macOS: RFB (Screen Sharing) + one ssh connection carrying
      │         the RFB tunnel, the window-list script and the clipboard
      ├─ Windows: FreeRDP 3, RemoteApp for one by one
      └─ windows: one xdg toplevel per remote window, or one for the screen
      ▼
 compositor: windows like any other (placement, desktops, tiling,
             the switcher, the app bar, capture)
```

| Piece | Is |
|---|---|
| `settingsPages` | A new contribution kind in the plugin model: a page of the settings window, shown as a tab and given its own plugin's `api`; the window knows nothing of the plugin, as with declared settings |
| `canvas.remote` | The Remote page, the accounts file in the plugin's storage, the `connect` action, the Test button |
| `wayland-canvas-remote` | A program of its own in `src/remote/`, C++26 like the compositor, on a glib main loop that carries the RFB connection, libsecret and the Wayland socket together; its RFB client is its own code, on OpenSSL's libcrypto and zlib |
| A session's state | Written by the session to `$XDG_RUNTIME_DIR/wayland-canvas-remote/<account>.json` (state, reason, pid), whole and renamed; at its end it says ended and why, so the row says why the last session ended after a shell reload too. The page reads it as it opens and follows it while open, so a shell reload loses nothing. A session that fails also says why in a notification |

A program of its own, because its windows are xdg-shell toplevels and every
window rule holds for them with no remote-only code in the compositor; because
the RFB and RDP decoders, fed by the network, then run in neither the
compositor nor the shell; and because a shell reload re-creates every plugin
object, every `Process` with it, while a detached session keeps running.

### The Remote page

```
 ┌ Shortcuts  Gestures  Session  Toolbar  Bar  Input  Remote  Plugins ┐
 │ Remote desktops                                          [ Add ]   │
 │ ┌────────────────────────────────────────────────────────────────┐ │
 │ │ Mac mini   macOS · mini.local        Connected    [Disconnect] │ │
 │ │ Studio     macOS · 10.0.0.7          Login refused   [Connect] │ │
 │ └────────────────────────────────────────────────────────────────┘ │
 │ Name [Mac mini     ]  System [macOS ▾]  Address [mini.local     ]  │
 │ User [marek        ]  Password [•••••••]                           │
 │ Windows (●) One by one ( ) One screen        Clipboard [on]         │
 │ Keys [Alt is Command ▾]  Connection [SSH ▾]  [Test] [Remove] [Save] │
 └────────────────────────────────────────────────────────────────────┘
```

### Keys

Every canvas shortcut includes Super, and Super+C and Super+V copy and paste
by sending Ctrl+Insert and Shift+Insert. A remote window turns those two into
Command+C and Command+V on the Mac, so the copy and paste chords work there as
in any window. Which local keys type the Mac's Command, Option and Control is
an account option; by default they lie as on a Mac keyboard: Ctrl is Control,
Alt is Command, Right Alt is Option, and Super stays the compositor's. Screen
Sharing has been measured reading the keysyms `Super_L` and `Alt_L` as Command
and `Meta_L` as Option; the measurement below confirms it on a current macOS.

## Decisions for the user

Each, once made, is written into the intent.

- [x] The RFB library (decided: an RFB client of our own, Apache-2.0, on this machine alone; Apple's own extensions to Screen Sharing in a phase of their own)
- [x] How a Mac is reached (decided: through SSH by default; an account may connect directly on a trusted network, where keys and picture travel in the clear after the login)
- [x] The default for typing the Mac's modifiers (decided: as a Mac keyboard lies: Ctrl is Control, Alt is Command, Right Alt is Option; Super stays the compositor's)
- [x] A capture agent installed on the Mac so a covered window stays whole and live (decided: no; only the Mac's built-in services serve a session, and nothing of ours is installed or left running there)
- [x] Where a session's windows open (decided: as any new window, where the user is looking, cascading)
- [x] The Mac's menu bar and Dock with windows one by one (decided: the menu bar as a window of its own; the Dock left out)
- [x] Remote apps in the app bar and the switcher (decided: the Mac's own icons, through xdg-toplevel-icon-v1 in the compositor)
- [x] Where the window list comes from, given the SSH setup it costs (decided: Remote Login stays; a time-boxed search found no window list in Screen Sharing's own protocol, so nothing changes)
- [x] Where the accounts live (decided: an entry of the plugin's own on the overview toolbar, a button just before the settings gear, which is always the last, that opens its own panel; never a tab of the settings window)
- [ ] What the app bar calls a remote app: each Mac app is an app of its own here, `wayland-canvas-remote.<account>.<bundle id>`, with no desktop entry, and an app without one is named by its app id. Proposed: the app bar names an app without a desktop entry by its first window's app name as the session gives it, "Finder on Mac mini", through a name the session sets on its windows (the user to decide)
- [ ] Windows the Mac has never shown: a window beneath others on the Mac has no pixels until the Mac shows it, so it is black, and as every window opens where the user is looking, those black windows land on top of the ones the Mac shows (on the test Mac, five black windows over its two Chrome windows). Proposed: the windows open in the Mac's order, its front window last, so the shown ones are on top, and a window never shown draws its app's icon and title in place of black (the user to decide)

## A Mac to measure

- [x] A Mac to test against: Screen Sharing and Remote Login on, an account allowed to share its screen, this machine's SSH key in its authorized keys (the user)
- [x] The read-only pass over a plain SSH session, nothing granted and nothing changed on the Mac (findings below)
- [x] Screen Recording and Accessibility granted to Remote Login on the test Mac (the user)
- [x] With those grants: titles; raising a window and its app through Accessibility and through activation, and the time until the screen shows it; the layer of an open menu; the findings written into the intent
- [ ] With a login (the account's password): the encodings the Mac sends, cut text both ways beside `pbcopy`, the modifier keysyms, and the layer of a tooltip with the pointer driven over RFB; with a second display attached, what an RFB 3.8 client gets of both

The test Mac and what the two passes found:

| Subject | Found |
|---|---|
| The Mac | Intel (x86_64), macOS 15.7.7, one display of 1680×1050 points at 2x; Screen Sharing limited to the test account, which is an admin |
| Screen Sharing | Answers `RFB 003.889`; to an RFB 3.8 client and to a 3.889 one alike it offers login types 30, 33, 36 and 35, so Apple's login (30) is the way in and no VNC password is set |
| The window list | A plain SSH session reads it: 35 windows on screen, and the displays with their density through `NSScreen`; the desktop session through `sudo` is not needed on this Mac |
| Titles | One window in 35 has a title without Screen Recording, so the app's name stands in; with Screen Recording granted to `/usr/libexec/sshd-keygen-wrapper`, all 34 do |
| Accessibility | Not granted to the SSH side at first (`AXIsProcessTrusted` false); granted to `/usr/libexec/sshd-keygen-wrapper`, true for a plain SSH session |
| Raising | AXRaise with AXFrontmost put another app's window in front in 30 ms. System Settings refuses AXRaise (-25205), and AXFrontmost alone brought its window in front in 160 to 175 ms. Activating the app through `NSRunningApplication` from SSH works too: 37 ms. A window of an app with several needs AXRaise; the app's activation is the fallback |
| Menus | An open menu is a window of its app at layer 101: the Apple menu, 266×285 |
| Locked | As the Mac locked and then stopped answering (asleep), loginwindow windows at layers 2000 and 2001 and a Window Server shield at 2147483646 covered the screen; a key posted from SSH went to the lock screen, and the menu opened by the pass stayed open beneath it |
| Layers | 0 the 11 ordinary windows, 24 the menu bar (owned by the Window Server), 25 its status items (23, one app each); the Dock is not on the list |
| Clipboard, icons | `pbpaste` and `sips` run over SSH |
| Bonjour | The Mac announces Remote Login and Screen Sharing, but its `.local` name resolves to its loopback addresses; its IP works |
| Screen Sharing's own protocol | No window list for a viewer: zDesk's measured notes of Apple's revision name none, the viewer's App Windows button is App Exposé, the server captures displays, and its one window-level path is SharePlay's ShareWindow, chosen on the Mac itself. From the Mac's screensharingd, ScreensharingAgent, AppleVNCServer and Screen Sharing, read and not run |
| Our session against it | `check` passes all six parts: the address, Apple's login with the 128-byte block, Remote Login (macOS 15.7.7), the window list (31 windows, 7 ordinary), titles (7 of 7) and a raise. The screen as one window connected, drew the Mac's screen fullscreen and scaled to fit, and Disconnect left nothing running. No key, pointer or clipboard input was sent: it would have typed into the Mac's focused app. Windows one by one, connected while the Mac was at its lock screen, showed its screen as one window, as it should; unlocked, it stayed one window until the lock test was fixed (the indicator below). With the fix, two seconds after an unlock it showed the Mac's seven app windows and its menu bar one by one, each with its app's icon and cut at 2x; a Chrome window raised on the canvas showed its page whole. Disconnect closed nothing on the Mac |
| The picture | One display of 1680×1050 points at 2x arrives as a 3360×2100 framebuffer: Screen Sharing sends the display's backing pixels, and the session presents them at buffer scale 2 |
| Being watched | While a viewer is connected, the Window Server shows `StatusIndicator`, 10×18 points in the menu bar at layer 2147483630; the session dictionary still says unlocked and on the console |
| Asleep | Pings answered in 200 to 680 ms and SSH did not connect within 30 s: a sleeping Mac does not wake for a session |

## Intents

- [x] `apps/remote-desktops.md`: accounts, the Remote page, a session's life, windows one by one and one screen, the keys, the clipboard, passwords, how a Mac and a Windows machine are reached, error states; its index row, its reading path and the glossary's terms
- [x] `shell/plugins.md` and `shell/settings.md`: the `settingsPages` contribution, contributed pages as tabs, the `canvas.remote` row, written with the code that adds them
- [x] `platform/cpp-standards.md`: the `src/remote/` folder, written with its first code

## The settings page, then the Remote desktops panel

- [x] `settingsPages` in the plugin model: the manifest kind, compiled and staged with the rest of its plugin so a plugin still loads whole or not at all, offered to the settings window as `api.shell.settingsPages`
- [x] The settings window shows each contributed page as a tab after Input, built with its own plugin's `api` and the list height the card leaves; the tab row keeps every label on one row
- [x] `canvas.remote`: the manifest, the accounts in `accounts.json` in its storage (a hand edit shows while the page is open), the list, add, edit and remove
- [x] Passwords stored and cleared through the Secret Service (`secret-tool`, the password on stdin); a missing or locked keyring said on the page, and no password kept anywhere else
- [x] Connect and Disconnect on each row, and the `connect` action with the account's id; one session per account; each row's state read from its session's state file, again after a shell reload
- [x] Test: `wayland-canvas-remote check` run for the account, each line shown with what to change on the machine when it fails
- [x] The Remote desktops panel: `canvas.remote` contributes a button on the overview toolbar (just before the gear, which is always the toolbar's last button) and the panel it opens beside the strip, holding the Remote page; the plugin contributes no settings page, and the settings window has no Remote tab; the intents, the guide and the scenarios' settings tab count say so
- [ ] The Remote page's scenarios open it from the toolbar button: `bar-remote_page` (`tests/scenarios/bar/remote_page.cpp`) and `remotepagelive` with its `failures` variant opened it as the settings window's Remote tab, so they are out of the build until they open the panel instead; their checks of the page itself stand, and remotepagelive's shell gains the toolbar; then their README entries

## The session program

- [x] `wayland-canvas-remote`: the meson target in `src/remote/`, built on the wlroots-free core helpers and installed beside the compositor; a glib main loop carrying the Wayland socket; one process per account, its state file, and its end when its last window closes, on Disconnect or when the compositor goes
- [x] Windows: one xdg toplevel per remote window, double-buffered shm with only the damage copied, the remote screen's density as the buffer scale so a Retina Mac is sharp at 1:1 on a 2x screen, the viewport scaling it otherwise; no decoration negotiated for a window the remote drew, server-side for the screen as one window
- [x] The pointer: motion, buttons and scrolling, touchpad scrolling gathered into wheel steps, at the remote point under it
- [x] Keys: xkbcommon keysyms to the remote, the account's modifier option, Ctrl+Insert and Shift+Insert as Command+C and Command+V
- [x] The remote cursor's shape as the pointer's image over a remote window
- [x] Text on the clipboard both ways while a remote window has the keyboard
- [x] The password read from the Secret Service through libsecret; a failure said in the state file and in a notification
- [x] Restore at login ([2026-10-30-1010-restore-at-login.md](2026-10-30-1010-restore-at-login.md)): an account connected when the session was saved reconnects at login when the Session page's choice reopens it, its screen window taking its saved place through xdg-session-management (a session per account); a named place holds the restore until its window comes back
- [x] Restore at login for windows one by one: each window named `<bundle id>:<Mac window id>` in its account's session, taking its saved place

## macOS: the screen as one window

- [x] Our RFB 3.8 client in `src/remote/rfb/`: the version and security handshake, Apple's login (type 30: Diffie-Hellman on the group the Mac sends, MD5 of the shared secret as the AES-128 key, the credential block under AES-128-ECB) on OpenSSL's libcrypto, ServerInit, the pixel format and encodings, framebuffer update requests and desktop size changes; over the SSH connection or directly, as the account says
- [x] The decoders: Raw, CopyRect, zlib and ZRLE (zlib and ZRLE are what the Mac sends at full quality), and the cursor pseudo-encoding; a rectangle in any other encoding ends the session with its name, never a wrong picture
- [x] Input and cut text: pointer events with the wheel as buttons, key events by keysym, ClientCutText and ServerCutText
- [x] One SSH connection per session (`BatchMode`, the user's own keys and config) carrying the RFB tunnel unless the account connects directly, the window-list script and the clipboard
- [x] A direct connection, for an account set to it: RFB straight to Screen Sharing's port, the page saying that keys and picture travel in the clear after the login; the window list and the clipboard still over Remote Login where it is on, else the screen as one window
- [x] The Mac's screen as one window with the compositor's title bar, opening fullscreen (on a desktop of its own when its desktop holds other windows), scaled to fit and keeping its shape
- [x] `check`: the address reached, the login, Remote Login, the window list, titles, raising a window, each with what to change on the Mac when it fails
- [x] An address that resolves to this machine, as a Mac announcing its loopback addresses over Bonjour makes its `.local` name do (127.0.0.1 and fe80::1, seen on the test Mac), named as such by `check` and on connect, never taken for the Mac
- [x] Ending and failing: a refused login (a wrong password, or an account Screen Sharing or Remote Management does not let in), an unreachable address, SSH refused, the connection dropping; each named on the page and in a notification, no process left behind

## macOS: windows one by one

- [x] The window-list script over SSH: the Mac's displays and on-screen windows (id, app, title, bounds, layer, order) as one JSON line on each change, in a plain SSH session or by the built-in way the measurement found, running only while the session lasts
- [ ] The desktop session through `sudo`, where the measurement needs it: a per-account switch, off by default, letting the session run the window-list script in the Mac's desktop session with `sudo launchctl asuser` and the account's password from the keyring; the page says what it allows (built, and its command line unit-tested; no scenario drives it yet, and the test Mac does not need it)
- [x] Which remote windows become windows, which become popups of which window (menus, tooltips) and which are left out: the Mac's menu bar as a window of its own, the Dock left out
- [x] Cutting: each window from the screen at its bounds and its display's density; a covered part keeps its last pixels
- [x] Bringing to the front: a click or the keyboard on a window raises it on the Mac first, by the means the measurement found, and the input goes once the screen shows it in front
- [x] Following the Mac: windows opening, closing, resizing and retitled there do the same here; a move on the canvas moves nothing on the Mac
- [x] From the canvas: closing a window closes it on the Mac; a resize resizes the Mac's window where Accessibility allows it, else the window keeps the Mac's size
- [x] Menus and tooltips as xdg popups of their window, exactly where the Mac put them, under the grab of the press that opened them
- [x] A window that leaves the Mac's screen (minimized to the Dock, its app hidden, on another Space) and comes back
- [x] The Mac locked or at its login window: its screen as one window until it is unlocked, then the windows one by one again
- [ ] Unlocking a locked Mac from the session, on a per-account switch, off by default: the account's password typed into the lock screen over Screen Sharing only while the window list says the account's own session is locked, then checked to have unlocked; never typed blind
- [x] No window list (Remote Login refused or off on a direct account, the list unreadable): the screen as one window, the reason on the page

## Icons

- [x] xdg-toplevel-icon-v1 in the compositor, on wlroots' helper: a window's own icon, drawn by the switcher and handed to the app bar through the window list; its rows in the protocols and Globals tables, and `shell/app-bar.md` and `windows/switcher.md` saying where an icon comes from
- [x] The Mac apps' icons: each remote app's icon read over Remote Login with the tools macOS ships (`sips` makes a PNG of an app's icon), kept per account, and set on its windows

## Apple's own revision of RFB (3.889)

The Mac's Screen Sharing speaks an undocumented revision of RFB to Apple's
own viewer; zDesk's measurements describe it, and a macOS update may change
it. Each box keeps RFB 3.8 working where the revision is refused.

- [ ] RFB 003.889 with Apple's extended ServerInit and its capability bitmap, its measured behaviour re-measured on the test Mac and kept as unit fixtures
- [ ] The encrypted record layer (SetEncryption and the rekey), so a direct connection is encrypted too; the intent's direct row says so
- [ ] The Mac's pasteboard through Screen Sharing itself (AutoPasteboard and its archives), text both ways, so a direct account shares the clipboard without Remote Login
- [ ] The display layout: each of the Mac's displays as a window of its own with one screen, and SetDisplay to pick one
- [ ] A virtual display sized to the window, on an Apple silicon Mac that offers it (SetDisplayConfiguration), behind a switch of its own since Apple's viewer never asks for it outside High Performance: the screen as one window then fills a screen here at its own size and density; the test Mac is Intel, so proving it needs an Apple silicon Mac

## Windows

- [ ] RDP through FreeRDP 3: the login (NLA), the desktop as one window sized to it (display control), the pointer, the keys, the clipboard (cliprdr); FreeRDP in both packages and the flake
- [ ] RemoteApp (RAIL): each remote window a window on the canvas through the same windows code, with its popups and states; what the Windows machine must allow
- [ ] Windows offered as a system on the Remote page, with Test lines of its own

## Packaging and the guide

- [x] Both packages and the flake: the new program, OpenSSL's libcrypto, zlib, libsecret and openssh
- [x] The guide: a Remote desktops page (Screen Sharing and Remote Login on the Mac, who may share the screen, the SSH key, the grants for the SSH side, the keys, what windows one by one can and cannot show); the settings page and the index rows

## Verification

- [x] Unit: Apple's login against fixed vectors (the Diffie-Hellman exchange, MD5 of the secret, AES-128-ECB of the credential block), the RFB decoders against captured rectangles, the window-list parser, the classification, cutting and the covered-part bookkeeping, the key mapping, the accounts file
- [x] A stand-in Mac: an RFB server with Apple's login serving a drawn screen of windows and logging the input it gets, an `ssh` stand-in first on PATH that tunnels to it and serves its window list and pasteboard, and a Secret Service stand-in on the private bus, never the user's keyring
- [x] Scenario: the Remote page adds, edits and removes an account by pointer and keys; the file and the keyring stand-in hold what they should; the screenshot shows it
- [x] Scenario: the screen as one window: connect, the Mac's screen on a desktop of its own in the screenshot, a click and typed keys reaching the stand-in at the right point and as the right keysyms, Super+V pasting as Command+V
- [x] Scenario: windows one by one: two stand-in windows as two windows with their own pixels, a click on the covered one raising it first, a window opening and closing on the stand-in opening and closing here, a menu as a popup, on a second output too
- [x] Scenario: a refused login, an unreachable address and SSH refused each say why on the page, and no process is left behind
- [x] Scenario: a shell reload with a session connected leaves it connected, and its row says so
- [x] Sanitizers over the session program: the buffers handed between the RFB decoders and the Wayland side
- [ ] On screen with a real Mac, nested and on the TTY: both ways of showing it, typing, scrolling, menus and the clipboard, at 2x (the user)
- [x] Warning-free build, every suite green, `tools/check.sh` clean

## Found along the way

- [x] A press on another client's window that dismisses a popup moves the keyboard there too: today the grab ends and the keyboard stays until a second press (the remotewindow scenario clicks twice for it)
- [x] The Secret Service stand-in, named `secrets.py`, shadowed Python's own `secrets` module, so the stand-in Mac logged nobody in: it is `secret_service.py`
- [x] Nix's shared wlroots hides `xdg_toplevel_interface`, which the session protocol's code needs: the compositor carries xdg-shell's interface code
- [x] Super+I hung the settings card from a one-pixel anchor, so the card sat at the output's left margin: it hangs from the output's centre
- [x] A log out with a session of windows one by one closes the Mac's windows, as each window's close turns into the Mac's close button, and then waits on the menu bar, which ignores a close. The compositor says on its control socket that the session is ending before it asks any window to close, and a remote session that is then asked to close disconnects and leaves the Mac's windows open
- [x] The sanitizers found the compositor leaking an idle source at exit: the outputs the backend destroys after the output configuration has finished each scheduled a publish that never ran. Nothing is published after it finishes (`restoreprotocol` and the `remoterestore` variants showed it)
- [x] While a viewer watches, macOS shows its indicator window (`StatusIndicator`, 10×18 points at layer 2147483630), and the window-list script took any window at layer 2000 or above for the lock screen's shield: a connected Mac always looked locked, so windows one by one never showed on a real Mac. A window above the lock layer counts only when it covers a display, as the lock screen's do

## Review findings

The review of the first wave found these; each is fixed with a test that would have caught it.

- [x] Apple's login block is 128 bytes, the user at 0 and the password at 64, each at most 63 bytes; the client and the stand-in Mac sent and took 256, so every real Mac would refuse every login. A longer user or password is refused before anything is sent, on the page and in the session
- [x] A client's icon name was opened as a file path (a FIFO froze Alt+Tab): a name a client chose is a name only
- [x] The RFB screen cap let a hostile server make the session hold about a gigabyte: the cap and every buffer are bounded, and the comment says the true worst case
- [x] The icon sizes advertised are the sizes the switcher and the app bar draw, at 1x and 2x
- [x] The icon PNG is written off the event loop, and the icon folder and the IPC socket share one path rule, the folder 0700
- [x] Tests that would not catch a plausible regression: buffers in an order where largest and first differ, a 2x output, an unmap without destroy, the folder emptied at start-up, opaque XRGB; going from one contributed page to another and their order; a page without a label, a page that cannot be made; a 4096-bit login group
- [x] The settings card stays on the screen however many pages plugins contribute
- [x] The stand-in Mac exits 2 on a missing world, as its README says

## Second review

The review of windows one by one, the session's input and the compositor's changes of the day found these; each is fixed with a test that would have caught it.

- [x] What the Mac sends is bounded: the window list's line, its windows and displays, how deep popups hang (the compositor recurses down a chain), geometry that would overflow, and the length of a title or app id; a list with no display falls back to the screen as one window with its reason
- [x] A key or button held when its window goes, when the session ends or when the list falls back is let go on the Mac, and modifiers still held as the keyboard enters another of the Mac's windows are pressed there again
- [x] A raise that waited past its hold never runs late over the window being typed in: raises go ahead of icons and the clipboard, and one no longer wanted does not run
- [x] A Mac window that comes back by itself does not take the keyboard from a local app: its activation names the session's focused window, and nothing is asked when none of its windows has the focus
- [x] Close and resize act on the Mac window they mean, matched by its own id rather than its place among windows of the same title; a second close of a closing window says nothing
- [x] The Mac's text in a notification or a check line is escaped, and control characters are dropped
- [x] Input that cannot reach the window it was for is dropped: the queue of a raise that failed or timed out, a press for a window the Mac has closed, a press on a window with no picture yet; a wheel over the covered part of a window raises it first
- [x] The clipboard is not read at all for an account that does not share it
- [x] A session's popups close from the top down however the session ends
- [x] The buffer scale comes from the framebuffer and the main display's size together, and a list whose sizes disagree with the picture falls back to the screen as one window
- [x] The Mac's own state: a restore's second counts from the restore and each window has a second of its own; a minimized window closes from the canvas; the window in front is the first window kept
- [x] A popup's grab ends when the session locks or a dialog takes the keyboard, which sent the password to the app whose menu was open, and when the compositor keeps a press for itself: a title bar, the empty canvas, Super+drag, the overview
- [x] The settings card's scenario takes the card's width from the settings window's own rule, and runs on a second output at scale 2
- [ ] The Mac scripts' remaining text checks in `test_remote_window_list.cpp` (window-list.js, app-icon.js and the calls the Accessibility scripts make) give way to running the scripts on the bridge `remote-mac-scripts` runs them on

## Windows one by one, parked behind a switch

A real Mac showed most of windows one by one's windows black: a window
another covers on the Mac has no pixels to show until it comes to the
front, and five of seven windows stayed covered. Giving the session room on
the Mac so none covers another is its own body of work
([2026-10-31-0837-remote-rooms.md](2026-10-31-0837-remote-rooms.md)); until
it lands, the mode moves behind a switch of its own, off by default.

- [x] `canvas.remote`'s own switch, `windowsOneByOne`, off by default on
      the Plugins page of Settings
- [x] While it is off, an account set to windows one by one connects with
      the screen as one window instead: the shell passes
      `--force-one-screen` to `wayland-canvas-remote connect`, leaving the
      account's own file untouched
- [x] The Remote page's form warns under the Windows field when one by one
      is chosen while the switch is off
- [x] The intent and the guide say so

