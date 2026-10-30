# Desktop entries

> Owns where app entries come from and how they are read: the
> directories, precedence, filtering, the Exec rules, the icon lookup
> order, which entry an app id names, and which autostart entries a login
> starts. The launcher built on them is in [launcher.md](launcher.md).

## Requirement

Adding an item to the launcher is done the standard desktop way: an
XDG `.desktop` file in `~/.local/share/applications`. Nothing is
registered anywhere else, and the launcher picks it up the next time
it opens.

## Behavior

| Rule | Behaviour |
|---|---|
| Directories | `$XDG_DATA_HOME/applications` and every `$XDG_DATA_DIRS/applications` |
| Re-read | the launcher reads them on every open — there is no cache to invalidate |
| Precedence | the user's copy of an entry wins over the system one with the same desktop-file id |
| Hiding | `Hidden=true` in the winning copy removes the entry altogether; `NoDisplay=true` keeps it out of the launcher's list, and it still names a window (below) |
| TryExec | an entry whose TryExec binary is missing is not listed |
| Terminal | `Terminal=true` runs the entry inside the terminal command (`${TERMINAL:-foot}`) |
| Exec quoting | quoted arguments in Exec allow double quotes only |

Icon lookup, in order:

1. The user's icon theme, read from gsettings in the compositor's own
   process: the loop never waits on a program for it.
2. That theme's `Inherits` chain.
3. `hicolor`.
4. Pixmaps.

Within a theme, directories of the Applications context come first;
the remaining theme directories serve icons stored elsewhere in the
theme.

Writing an entry: a `.desktop` file per the XDG specification, placed
in `~/.local/share/applications` and checked with
`desktop-file-validate`.

### The entry an app id names

A window's app id names the desktop entry it belongs to, by one rule, the
compositor's. The window list reports the entry's id, and the app bar and the
restore at login ([../workspace/restore-at-login.md](../workspace/restore-at-login.md))
read it from there.

| Step | The entry whose |
|---|---|
| 1 | id (the file name without `.desktop`) is the app id |
| 2 | id equals the app id, ignoring case |
| 3 | `StartupWMClass` is the app id |
| 4 | `StartupWMClass` equals the app id, ignoring case |
| 5 | id's last dot-separated part equals the app id, ignoring case (`org.mozilla.firefox` for `firefox`) |

The first step that finds an entry answers; where it finds several, the one
whose id sorts first. The entries are the launcher's, with its precedence and
its filtering, except that `NoDisplay` ones count: an entry with
`Hidden=true`, or whose TryExec binary is missing, is never a match. An app id
that no entry names, and an empty one, name none.

### Autostart entries

A login starts the XDG autostart entries
([../workspace/session-services.md](../workspace/session-services.md)), and
the restore at login reads the same ones to know which apps the login starts
itself ([../workspace/restore-at-login.md](../workspace/restore-at-login.md)).

| Rule | Behaviour |
|---|---|
| Directories | `$XDG_CONFIG_HOME/autostart` (default `~/.config/autostart`) and every `$XDG_CONFIG_DIRS/autostart` (default `/etc/xdg/autostart`), the `.desktop` files directly in them |
| Precedence | the first copy of a file name wins, the user's over the system's; the copy that wins decides even when it is left out below, so a user's hidden copy hides the system's |
| Left out | `Hidden=true`; `X-GNOME-Autostart-enabled=false`; a TryExec binary that is missing; `OnlyShowIn` naming none of this desktop's names; `NotShowIn` naming one |
| This desktop | the names `wayland-canvas` and `wlroots`, the `XDG_CURRENT_DESKTOP` every client of this compositor sees (`wayland-canvas:wlroots`), compared exactly. They are the compositor's own: what the environment held when it started does not change them |
| An app is autostarted | when the entry its app id names has the id of an entry that is not left out, or when the app id names one of those entries by the rule above |

## Design considerations

- **The standard is the whole point** — an entry written for any
  desktop environment works here unchanged, and what the launcher
  lists is exactly what the desktop standards say is installed.
- **Re-reading on open keeps the launcher honest** for the price of
  one directory scan; a cached list would need invalidation hooks
  that a file drop has none of.
- **One key-file reader** (`text::parse_ini`) serves desktop entries and
  icon-theme `index.theme` files, and it reads the way the desktop
  entry specification does: the `[Desktop Entry]` group alone counts,
  `#` comments and CRLF line ends are skipped, a NUL ends the file.
- **One rule for which entry a window belongs to**, in the compositor,
  so the app bar's names and icons and the apps a restore reopens
  cannot disagree about an app. The window list answers at every
  change of a window, so the compositor reads the entries again when
  one of the directories changes, not on a timer and not per answer:
  the answer that sees the change is given from the entries the
  compositor has, they are read again when the event loop is idle, and
  the window list is announced again if it names other entries then. Only
  the first answer reads them in the answer, having none to give.
- **A restore never starts an app twice.** An app counts as autostarted by
  the entry rule over the same entries the login starts, so an autostart
  entry that names the app's entry, or the app itself, is enough to leave it
  to the login.

## Error states, corner cases

- `index.theme` directory lists are comma-separated; a reader that
  splits them on `;` finds no theme directories at all and only
  pixmaps icons appear.
- An entry that fails its rules — hidden, or TryExec missing — is
  simply absent from the list; it is not an error to surface.

## Cross-links

- [launcher.md](launcher.md) — opening, ranking, keys, launching.
- [../workspace/build-and-run.md](../workspace/build-and-run.md) —
  running the compositor that hosts the launcher.
- [../workspace/session-services.md](../workspace/session-services.md) —
  what a login starts, the autostart entries included.
- [../workspace/restore-at-login.md](../workspace/restore-at-login.md) —
  the apps a login reopens.
