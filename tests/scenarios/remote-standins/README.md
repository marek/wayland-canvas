# The stand-in Mac

A scenario that needs a Mac gets two programs, both run by the system
`/usr/bin/python3` (which has `cryptography`; nothing is installed from pip), and
when the program under test connects to the Mac's address itself, a third piece:

| Program | Stands in for |
|---|---|
| `mac.py` | Screen Sharing: an RFB server with Apple's login over a screen it draws from the world file |
| `bin/ssh` | Remote Login: an `ssh` for the scenario's PATH that tunnels to `mac.py` and answers the few commands a session runs |
| `connect_redirect.c` | The network: an `LD_PRELOAD` library, built by meson, that sends a connect to one address and port to another, so a program that connects for itself (the check's connect to the Mac's own ports) reaches a stand-in under a documentation address |

`mac.py` and `bin/ssh` share one file, the **world**, which the scenario writes and changes at
will. `mac.py` serves it, `bin/ssh` reads it, and neither writes it. What a
command on the Mac changes (a window raised, closed or resized) goes in a
**state file** beside it, so the world stays the scenario's. Both programs read
the two through `mac_world.py` in this folder.

## Running

```
mac.py --world <world.json> --port-file <port> --log <input.jsonl>
```

- It listens on 127.0.0.1, port chosen by the system, and writes the port
  (decimal, one line) to `--port-file` once it is listening. It writes the
  same line to `<world.json>.port` too, which is where `bin/ssh` looks, so the
  two agree whatever `--port-file` is called.
- It exits 2, the sentence on stderr, when the world cannot be read at the start
  (no such file, not JSON, not a world), 0 on SIGTERM or SIGINT. It never
  forks; the scenario that started it stops it.
- It polls the world's file every 50 ms and takes a change at once: the file's
  mtime, size or inode changes. A file that is not JSON yet (a write in
  progress) or not a world keeps the last good world until the next change.
  Writing to a new name and renaming is the safe way.
- Several clients may be connected at once; each has its own pixel format,
  encodings and zlib streams.
- stderr says what happens (connections, logins, the encodings a client asks
  for). Scenarios assert on the log, not on stderr.

`bin/ssh` needs `CANVAS_STANDIN_MAC=<world.json>` in its environment and the
folder holding it first on PATH. `mac.py` must be running for a tunnel, but
not for the commands.

## The world

```json
{
  "user": "marek", "password": "secret", "uid": 501,
  "refuse-login": false,
  "dh-group": 1024,
  "screen": {"width": 1280, "height": 800, "scale": 2},
  "menubar": true,
  "windows": [
    {"id": 101, "app": "Finder", "pid": 400, "bundle": "com.apple.finder", "title": "Documents",
     "x": 40, "y": 60, "width": 300, "height": 200, "layer": 0, "color": "#3366cc"}
  ],
  "pasteboard": "text on the Mac",
  "cut-text": null,
  "drop": false,
  "encoding": null,
  "locked": false,
  "ssh": {"refuse": false, "accessibility": true, "list-needs-sudo": false}
}
```

| Field | Default | Rule |
|---|---|---|
| `user`, `password` | `""` | What Apple's login accepts, compared as UTF-8; `password` is also what `sudo` accepts |
| `uid` | `501` | The login user's uid, 0 to 4294967295: what `id -u` prints and the only one `launchctl asuser` takes |
| `refuse-login` | `false` | `true` fails every login, the right password too |
| `dh-group` | `1024` | The group Apple's login is served in, by the bits of its prime: `1024` or `4096`. A world naming another is not a world |
| `screen` | 1280 x 800, scale 1 | `width` and `height` are pixels, 1 to 65535; `scale` is the Retina factor |
| `menubar` | `false` | Draws the menu bar strip |
| `windows` | none | Listed front to back. `id` (0 to 4294967295), `x`, `y`, `width`, `height` (points) and `color` (`#rrggbb`) draw the picture. `pid` (0 to 2147483647), `app`, `bundle`, `title` (all empty or 0 by default) and `layer` (0) are what the window list says. `resizable` and `closable` (both `true`) say whether a resize and a close are taken. `minimized` (`false`) puts the window in the Dock: it is not drawn, and the window list gives it after every on-screen window, off screen. `icon` (`#rrggbb`, none by default) is the colour of its app's icon. A window id is listed once |
| `displays` | the screen as one display | Each `{"id", "x", "y", "width", "height", "scale", "main"}` in points, `id` from 1 and unique, `scale` above 0, exactly one `main`. Without it the window list has one main display at the origin, as large as `screen` in points |
| `locked` | `false` | The window list's `locked` |
| `pasteboard` | `""` | What `pbpaste` prints, until a `pbcopy` after it |
| `cut-text` | `null` | A string is sent as ServerCutText: once to each connected client when it changes to that string, and once to a client that connects while it is set. Back to `null` and then to the same string is a change |
| `drop` | `false` | `true` closes every connection now and each new one as it arrives |
| `encoding` | `null` | `"raw"`, `"zlib"` or `"zrle"` picks the encoding of ordinary rectangles when the client listed it (raw always); otherwise the client's first choice among them |
| `ssh.refuse` | `false` | `true` makes `bin/ssh` refuse every connection and command |
| `ssh.accessibility` | `true` | `false` makes raise, close and resize answer that Accessibility is not granted to the SSH side |
| `ssh.list-needs-sudo` | `false` | `true` makes a plain `osascript` run of `window-list`, `raise`, `close` or `resize` act as an SSH session with no desktop session; only the `sudo` path works |
| `ssh.list-lag` | `0` | Seconds, 0 to 10, from a change of the world or the state to the line `window-list` prints for it: the Mac draws a change at once and its list script reads it a poll later. The picture is not delayed |
| `ssh.window-list` | `null` | A string is what the window-list script prints in place of its line, for a scenario that needs a line the parser refuses |
| `ssh.error-line` | `null` | A string is the last line `bin/ssh` prints on stderr when it fails, in place of `Permission denied (publickey).` for a refusal and of `Killed by signal N.` for a `window-list` that SIGTERM ends. It is JSON text, so a lone surrogate `\udcXX` stands for the byte `XX`, which lets a scenario print bytes that are not UTF-8 |

A change of `screen.width` or `screen.height` sends DesktopSize to the clients
that asked for it; clients that did not keep the size they were told, the new
picture cropped or padded with black.

## What it speaks

- It announces `RFB 003.889` and accepts `RFB 003.008` or `RFB 003.889` as
  3.8. It offers security types 30, 33, 36 and 35 and serves 30, Apple's
  login. Anything else the client picks gets a failed SecurityResult.
- Apple's login: by default generator 2 and the 1024-bit second Oakley group
  (RFC 2409), key length 128; `dh-group` 4096 is generator 5 and RFC 3526's
  4096-bit group 16, key length 512. The shared secret is as many bytes as the
  key length, big-endian; the AES-128 key is its MD5; the client sends 128
  bytes of ECB ciphertext (64 for the user name, 64 for the password, each at
  most 63 bytes of UTF-8 then a NUL, as in noVNC's `_negotiateARDAuthAsync`),
  then its public key, as many bytes as the key length.
  A failure is SecurityResult 1 with an empty reason string, then the
  connection closes, as a Mac gives no reason.
- ServerInit is the screen's size, the name `Stand-in Mac`, and a pixel
  format the client has to replace to read the pixels as they are: 32 bits,
  depth 24, **big-endian**, red 16, green 8, blue 0. SetPixelFormat takes any
  true-colour format of 8, 16 or 32 bits in either byte order; a colour map is
  refused by closing the connection.
- Encodings, in the client's order among Raw (0), zlib (6) and ZRLE (16),
  Raw when it lists none, plus CopyRect (1), Cursor (-239) and DesktopSize
  (-223). Other encodings in SetEncodings are ignored; LastRect is never sent.
  ZRLE and zlib each keep one zlib stream for the connection, flushed with
  Z_SYNC_FLUSH at the end of every rectangle.
- Updates follow RFC 6143. A non-incremental request is answered at once with
  its whole area; an incremental one when a pixel in its area differs from what
  the client was last sent, and then with the changed bands only, each cut to
  its changed columns. Nothing is sent unasked.
- CopyRect is sent, first in its update, for a window that kept its id and
  size and moved, when the client holds those pixels (checked pixel by pixel)
  and asked for CopyRect; never for a non-incremental request.
- ZRLE chooses each 64 x 64 tile's subencoding by the smallest size among
  raw, solid, packed palette (2 to 16 colours), plain RLE and palette RLE,
  so a drawn screen has all of them: solid tiles on the background and window
  bodies, packed palettes on a window's checkered stripe, RLE on the gradient
  and stripe bands of the wallpaper, raw on its noise. Runs cross the end of a
  row, as the spec allows.
- Cursor: the first update to a client that asked for it carries an arrow of
  12 x 19 pixels, black outline, white fill, hotspot (0, 0).
- DesktopSize is the last rectangle of its own update; the client's next
  request is answered with the whole new picture.
- Not spoken: Bell, colour maps, the extended clipboard, other Apple
  extensions.

## The picture

Everything is drawn in screen pixels from the world's points: a length of `n`
points is `round(n * scale)` pixels (Python's `round`, ties to even, at least
1 for the border, the checker square and the menu bar's line), a position is
`round(position * scale)`. Pixels are 0xRRGGBB.

**Background** `#20303f`, and the **wallpaper strip** over the bottom
`height // 4` rows, in three bands of `width // 3` columns (the last takes the
remainder):

| Band | Pixel at column `x`, row `y` |
|---|---|
| Left: gradient | red `32 + x * 160 // third`, green `64 + (y - top) * 96 // rows`, blue `0x80` |
| Middle: stripes | stripe `k = ((x - third) // 6) % 24`, colour red `40 + 9k`, green `200 - 7k`, blue `90 + (13k) % 120` |
| Right: noise | `h = ((x * 73856093) ^ (y * 19349663)) & 0xFFFFFFFF; h = (h * 2654435761) & 0xFFFFFFFF; h ^= h >> 15`, colour `h & 0xFFFFFF` |

(`top = height - height // 4`, `rows = height - top`, `third = width // 3`.)

**A window** is drawn back to front (the last in the list first), its box
`(round(x*s), round(y*s))` to `(round((x+width)*s), round((y+height)*s))`,
clipped to the screen, from the outside in:

| Part | Where | Colour, for `color` = `c` |
|---|---|---|
| Border | the box's outer `max(1, round(2 s))` pixels | `c * 3 // 5` per channel |
| Title bar | inside the border, `round(20 s)` rows from the top | `c + (255 - c) * 2 // 5` per channel |
| Body | the rest | `c` |
| Stripe | in the body, `round(8 s)` columns wide starting a quarter of the body's width from its left, full height of the body; a checker of squares of `max(1, round(2 s))` pixels, the square at the stripe's top-left corner being the ink | ink and `c` alternate; ink is white when `c`'s luminance `(299r + 587g + 114b) // 1000` is under 128, black otherwise |

The centre of a window of ordinary size is its body, `c` exactly. The list
order is the stacking order; `layer` is not looked at.

**The menu bar**, when `menubar` is set, drawn last over everything:
the top `round(24 s)` rows `#ececec`, the last `max(1, round(s))` of them
`#b0b0b0`, and five items of `#3c3c3c`, the nth (0 to 4) from
`round((10 + 60n) s)` to `round((54 + 60n) s)` columns and from `round(8 s)`
to `round(16 s)` rows. The strip's right end is plain.

## The log

`--log` is appended to, one JSON object per line, flushed at once, one line
per input the clients send and in the order they arrive:

```json
{"type": "pointer", "x": 10, "y": 20, "buttons": 1}
{"type": "key", "keysym": 99, "down": true}
{"type": "cut-text", "text": "..."}
```

`buttons` is the RFB button mask (bit 0 left, 1 middle, 2 right, 3 and 4
wheel up and down, 5 and 6 wheel left and right). `text` is the
ClientCutText's Latin-1 bytes decoded. `bin/ssh` appends the lines for sudo, raise,
close, resize and app-icon that the Mac's scripts section describes.

## `bin/ssh`

It takes ssh's own options, reads the ones it needs and ignores the rest
(`-o Key=Value` and `-o "Key Value"`, bundled flags, options attached to their
letter or after the host). The host and user are not looked at. Every
invocation except `-O` and `-V` first reads the world, and fails with 255 when
`CANVAS_STANDIN_MAC` is unset or unreadable or when `ssh.refuse` is set, in
which case it prints `Permission denied (publickey).` (or `ssh.error-line`) on stderr and does
nothing else (a real ssh prefixes `user@host: `).

| Invocation | Does |
|---|---|
| `-W localhost:5900` (or `127.0.0.1:5900`) | Pipes stdin and stdout to the stand-in's RFB port; stdin's end half-closes the link and the link's end exits 0. Another target, or no `mac.py` running, prints `channel 0: open failed: connect failed: Connection refused` and `stdio forwarding failed` and exits 255 |
| `sw_vers` | Prints `ProductName:` `macOS`, `ProductVersion:` `15.7.7` and `BuildVersion:` `24G720`, each line a name, two tabs and a value; `-productName`, `-productVersion` and `-buildVersion` print one value |
| `pbpaste` | Prints the pasteboard |
| `pbcopy` | Sets the pasteboard to its stdin |
| `osascript -l JavaScript - <argument>...` | Runs one of the five scripts below |
| `id -u` | Prints the world's `uid` |
| `sudo -S [-p <prompt>] launchctl asuser <uid> osascript -l JavaScript - <argument>...` | Reads one line of stdin a byte at a time, as sudo does, for the password and leaves the rest for the script. A line that is not the world's `password` prints `Sorry, try again.` and `sudo: 1 incorrect password attempt` on stderr and exits 1. Then `launchctl asuser` takes the world's `uid` or the word `$(id -u)`, which a Mac's shell turns into it, and runs the script as `osascript` does; any other uid prints `launchctl asuser: no such user` and exits 1. Another command, or `sudo` without `-S`, is refused |
| anything else | `zsh:1: command not found: <name>` on stderr, exit 127 |
| `-O check`, `-O exit` or `-O stop` with `-S path` or `-o ControlPath=path` | `check` prints `Master running (pid=N)` and exits 0; `exit` and `stop` end the master and exit 0; with no master they print `Control socket connect(path): No such file or directory` and exit 255 |
| `-M`, or `-o ControlMaster=yes|ask|auto|autoask`, with a ControlPath | Makes this process the master: a file at ControlPath holding its pid while it lives. With `-N` it stays up until it is killed (it prints `Killed by signal 15.` and exits 255) or `-O exit` ends it (exit 0); with a command, only for the command. With `-o ControlPersist=<time>` a detached master is started instead and the invocation goes on as its client; the master leaves when `-O exit` says, or after the time without a client (each invocation, and a tunnel every second, touches the file). With `auto`, a live master is used, not replaced |
| `-f` | The process goes to the background once the master is registered, with stdin from /dev/null; stdout and stderr stay open, as with ssh |
| `-N` alone | Stays up until killed |
| no command, no `-N` | Prints `ssh: the stand-in has no login shell`, exit 1 |

Commands are the words after the host joined and split as a shell would:
leading `NAME=value` words are dropped and a `/usr/bin/` prefix is allowed.

Beside the world, `bin/ssh` uses:

| File | Holds |
|---|---|
| `<world>.port` | `mac.py`'s port, written by `mac.py` |
| `<world>.pasteboard` | What the last `pbcopy` read, byte for byte |
| `<world>.pasteboard.seed` | The world's `pasteboard` value at that `pbcopy`, as JSON |
| `<world>.state`, `<world>.state.lock` | What raise, close and resize changed, and the lock they take turns on |
| `<world>.logpath` | Where `mac.py`'s log is, written by `mac.py` |

`pbpaste` prints the pasteboard file while the world's `pasteboard` is what it
was at the `pbcopy`, and the world's own text once the scenario has changed it,
so a scenario sets the Mac's clipboard by editing the world and reads it
by running `bin/ssh <host> pbpaste`. The RFB clipboard (ClientCutText and
ServerCutText) and the pasteboard are separate: nothing copies one into the
other.

## The Mac's scripts

`bin/ssh <host> osascript -l JavaScript - <argument>...` is how a session runs its
scripts: the script is on stdin and runs once stdin has been read to its end, as
on the Mac. Its first line, `// wayland-canvas-remote: <name>`, says which of the
five it is. Another first line prints `osascript: the stand-in does not know the
script that starts '...'` and exits 1; so does any `osascript` that is not `-l
JavaScript -`. The arguments of `window-list`, `raise`, `close` and `resize` are
numbers (a wrong count exits 1).

| Script | Arguments | Does |
|---|---|---|
| `window-list` | none | Prints the window list's line now, and another on each change of the world or the state, until its stdout closes; after two silent seconds it prints an empty line instead, as the Mac's script does |
| `raise` | `pid window` | Moves the window to the front of its layer; a minimized window is restored first |
| `close` | `pid window` | Removes the window, a minimized one too |
| `resize` | `pid window width height` | Gives the window that size, in points, a minimized one too |
| `app-icon` | `bundle <identifier>` or `pid <number>`, then each size | Prints the app's icon at each size; see The icons |

With `ssh.list-needs-sudo` set, a plain run of any of the first four (not through `sudo`) behaves as an SSH session with no desktop session: `window-list` prints `{"displays":[],"windows":[],"locked":false}` and then only its quiet lines, whatever the world holds, and the others answer `no GUI session`.

**The line** is `{"displays": [...], "windows": [...], "locked": <bool>}`,
compact on one line, from the world: its displays, its windows with the menu bar's window
when `menubar` is set (id 4294967295, pid 150, app `Window Server`, title `Menubar`, layer 24,
the top 24 points of the main display, in front of the on-screen windows of lower layers),
and `locked`. The on-screen windows come first, front to back, the minimized ones
after them in the world's order. A window's members are `id`, `pid`, `app`, `bundle`, `title`,
`x`, `y`, `width`, `height`, `layer` and `onscreen` (`false` for a minimized window).
When `ssh.window-list` is text, that text is printed in place of the line.

**The answer** of `raise`, `close` and `resize` is one line, `{"ok":true}` or
`{"ok":false,"reason":"..."}`, with exit 0. A command is refused when:

| Reason | When |
|---|---|
| `no GUI session` | `ssh.list-needs-sudo` is `true` and the run is plain; checked first |
| `Accessibility is not granted to the SSH side` | `ssh.accessibility` is `false` |
| `no window <window> of pid <pid> on screen` | `raise` or `resize`, and no layer 0 window of that id and pid is in the world, a minimized one included |
| `no window <window> of pid <pid>` | `close`, and no layer 0 window of that id and pid is in the world; a minimized one is in it, so a close of it is taken |
| `the window has no close button` | `close`, and the window's `closable` is `false` |
| `AXSize was refused (-25205)` | `resize`, and the window's `resizable` is `false` |
| `<width> x <height> is no size` | `resize` with a side that is not above 0; checked before the window |

Each command, refused ones too, is appended to `mac.py`'s `--log` as one line:

```json
{"type": "unminimize", "pid": 401, "window": 102, "ok": true}
{"type": "raise", "pid": 401, "window": 102, "ok": true}
{"type": "close", "pid": 400, "window": 101, "ok": false}
{"type": "resize", "pid": 401, "window": 102, "width": 100, "height": 40, "ok": true}
{"type": "app-icon", "arguments": ["bundle", "com.apple.finder", "32", "64"], "ok": true}
```

A `raise` of a minimized window logs `unminimize` first, then its own `raise` line: the Mac's
script sets the window's minimized state to false before it raises. A window that is not minimized
logs the `raise` alone.

A run through `sudo` first logs one line of its own, whether or not the password was right, and
then the script's lines when it ran:

```json
{"type": "sudo", "uid": 501, "script": "raise", "ok": true}
```

`uid` is the one `launchctl asuser` was given, the world's for `$(id -u)`; `script` is the
script's name, `null` when its first line names none of the five; `ok` is whether the password
was right. The password is never logged.

`bin/ssh` finds the log through `<world>.logpath`, which `mac.py` writes at the
start; with no `mac.py` running before it, nothing is logged.

**The state file**, `<world>.state`, holds what the commands changed, as JSON,
written whole through a lock (`<world>.state.lock`) and renamed into place:

```json
{"raised": [102], "closed": [101], "restored": [103], "sizes": {"102": {"width": 100, "height": 40}}}
```

It is laid over the world each time either is read, by `mac.py` for the picture
and by `bin/ssh` for the line and the answers: closed windows are gone, sized
ones have their new size, restored ones (a raise of a minimized window) are no longer
minimized, and raised ones come first among the windows of their layer (the latest raise first).
A change to either
file is taken at once. The state lasts until it is deleted: a scenario that
reuses a window id after closing it, or wants its sizes back, removes
`<world>.state`.

**The icons.** `app-icon` prints one line, `{"ok":true,"icons":[{"size":32,"rgba":"..."}]}`
with an icon for each size asked, in that order, `rgba` the base64 of `size` x `size`
premultiplied RGBA pixels, rows packed. An icon is drawn from the world: the square that
starts `size // 8` pixels in from each edge, the rest transparent, its outermost ring at
alpha 128 and the inside opaque. The square is all of `icon` (`#rrggbb`) when a window of
the app has one. Otherwise it is a grid of 4 x 4 cells of two colours, taken from the
SHA-256 of `bundle:<identifier>`, or of `name:<app>` for a `pid` whose window has no
bundle: bytes 0 to 2 are the first colour, 3 to 5 the second, and bit `x` of byte `6 + y`
says the cell in column `x` and row `y` is the first. Apps with the same `icon` colour
look alike; a bundle identifier no window has is an app that is not on screen, and has an
icon all the same. A refusal is `{"ok":false,"reason":"..."}` with exit 0, as the
script's:

| Reason | When |
|---|---|
| `the sizes wanted are whole numbers of pixels from 1 to 1024` | no size, or a size that is not a whole number from 1 to 1024; checked first |
| `no app has the bundle identifier <identifier>` | `bundle` with an empty identifier |
| `no app runs as pid <pid>` | `pid` that no window of the world has |
| `<word> is neither bundle nor pid` | the first argument is neither |
