# Packaging

> Owns the distribution packages, the session file, the default-session rules
> per display manager, and the install/uninstall guarantees. Building in
> general is owned by [build-and-run.md](build-and-run.md).

## Requirement

Two package formats come out of the build system — a `.pkg.tar.zst` for Arch
and Arch-based distributions and a `.deb` for Debian and Ubuntu — and one
installer flow asks whether wayland-canvas should be the default session.
Removing the package, through the installer or with a plain `pacman -R` or
`apt remove`, always leaves a working login: any default this package set is
restored before the session file disappears.

## Packages

| Subject | Rule |
|---|---|
| Contents | the `wayland-canvas` binary, `wayland-canvas-agent-usage`, `wayland-canvas-remote` (the remote desktop session program, [../apps/remote-desktops.md](../apps/remote-desktops.md)) and `wayland-canvas-session` in `bin`, `wayland-canvas.desktop` in `share/wayland-sessions`, `wayland-canvas-portals.conf` in `share/xdg-desktop-portal`, the top bar's Quickshell config in `share/wayland-canvas/shell` and its plugins in `share/wayland-canvas/plugins`, the session target `wayland-canvas-session.target` in the systemd user unit directory ([session-services.md](session-services.md)), the lock screen's PAM service as `sysconfdir/pam.d/wayland-canvas` ([../shell/lock.md](../shell/lock.md)), the licence (`/usr/share/licenses` on Arch, `/usr/share/doc/wayland-canvas/copyright` on Debian) |
| Build commands | `tools/package.sh` builds both formats, `--arch` / `--deb` one of them; `ninja -C build packages`, `package-arch`, `package-deb` call the same scripts. Artifacts land in `dist/` at the repo root, whoever built them, and each build ends by naming its package in a `package-arch.sh: built <path>` or `package-deb.sh: built <path>` line; `package.sh` repeats those as `package.sh: built <path>` after the version, so a caller never has to look in `dist/` |
| Version | the git tag, said by `tools/version.sh` and read by meson, the source tarball and both package builds alike: a commit tagged `v<version>` is that version, the highest of several tags on one commit; a commit past the last tag is `<version>.r<commits since>.g<short hash>`, which pacman and dpkg both order after that tag and before the next; a commit with no tag behind it is `0.0.0.r<commits>.g<short hash>`. The source tarball, its `.git` stripped, carries its version in a `VERSION` file; a tree that is neither a checkout nor such a tarball has no version and does not build. A tag whose version pacman or dpkg cannot take (a hyphen, an underscore) fails the build. A Nix flake sees no tags: its build writes `VERSION` as `0.0.0.r<revision count>.g<short hash>` |
| Arch build | `makepkg` over a tarball of the local source tree (the wlroots subproject included, `.git` stripped), built by the same meson native file as a normal build, installed with `--skip-subprojects=wlroots` because wlroots is linked in statically |
| Static wlroots | both builds run `meson setup --force-fallback-for=wlroots`, so the wlroots subproject is linked in whether or not the machine has a `wlroots-0.20` installed: no packaged binary links `libwlroots` |
| Xwayland support | always compiled in: the static wlroots of both builds has Xwayland, and the compositor's X11 code needs its headers and xcb |
| Runtime dependencies | every installed binary decides them, not just the compositor: the Arch `depends` names sqlite because the agent-usage helper links it, and openssl, zlib and libsecret because the remote session program links libcrypto, zlib and libsecret; `dpkg-shlibdeps` is run over each ELF under `usr/bin`. The Debian `Depends` adds the computed libraries to what the control file names itself |
| Debian build | inside a rootless Debian root filesystem downloaded from the official image registry, cached under `tmp/dl/`, entered with user namespaces (`unshare --map-root-user --map-auto`); build dependencies installed there by apt; `Depends` computed by `dpkg-shlibdeps` from the built binary |
| Debian release | the one whose toolchain builds the C++26 library features the compositor needs (`std::function_ref`, `std::inplace_vector`, `std::print`); the in-root build probes exactly those three features before compiling, so an unsuitable `--dist` override fails early |
| Prompts | never from the packages themselves: pacman forbids prompts in install scripts, and the Debian maintainer scripts stay non-interactive. `tools/install.sh` is the one flow that asks, for both formats |
| Removal hooks | Arch `pre_remove` and Debian `prerm` run `wayland-canvas-session restore`; Debian `postrm purge` removes `/var/lib/wayland-canvas` |
| Tag builds | a `v<version>` tag — or a manual run — builds both formats on GitHub Actions and drafts a release from them (below) |
| Recording runtime | required: ffmpeg is in `depends` on Arch and `Depends` on Debian — every recording is encoded by it, so recording works on any install ([../apps/capture.md](../apps/capture.md)). The compositor runs it rather than links it, so no library list finds it |
| X11 runtime | optional: xorg-xwayland is `optdepends` on Arch and `Recommends` on Debian — X11 applications run through it ([../windows/x11.md](../windows/x11.md)), and the package is complete without it |
| Top bar runtime | optional: quickshell is `optdepends` on Arch and `Recommends` on Debian (in sid) — the compositor starts the bar when `qs` is on PATH (`-B` turns it off), and the package is complete without it ([../shell/bar.md](../shell/bar.md)) |
| Screen sharing runtime | optional: xdg-desktop-portal-wlr is `optdepends` on Arch and `Recommends` on Debian — apps share screens through it ([../platform/protocols.md](../platform/protocols.md#screen-sharing)), and the package is complete without it |
| Remote desktops runtime | required: openssh (`openssh-client` on Debian) and libsecret's `secret-tool` (in Arch's `libsecret`, which the session program links as well; `libsecret-tools` on Debian) are in `depends` and `Depends` — a Mac is reached through Remote Login, whose `ssh` the session program runs, and the Remote page keeps each password through `secret-tool`, so remote desktops work on any install ([../apps/remote-desktops.md](../apps/remote-desktops.md)). Both are run rather than linked, so no library list finds them. The Secret Service that holds the passwords is the login session's own, not the package's |

## Release builds

A pushed tag named `v<version>` builds the release: one job per format,
each in its distribution's own container (`archlinux:base-devel`,
`debian:sid`), calling the same `packaging/` scripts the local flow calls.
The container *is* the environment `tools/package-arch.sh` and
`tools/package-deb.sh` reproduce on a contributor's machine, so neither
makepkg's source tarball nor the rootless root filesystem is rebuilt there:
`tools/package.sh --here` skips both: makepkg runs in place as the image's
`nobody` (it refuses to run as root, and no account is ever created), and
`packaging/debian/build-deb.sh` runs in the container itself.
`--here` needs root for apt and says so when it does not have it.

| Subject | Rule |
|---|---|
| Trigger | a pushed `v*` tag, or a manual run from the Actions tab; nothing on a push to a branch |
| Version | the tag's: both jobs check out the whole history with its tags, so a tag build is that tag's version and a manual run is the version of the commits past the last tag ([Packages](#packages)) |
| Build dependencies | named once, in each format's own build file: the Arch job installs the `makedepends` it reads from `packaging/PKGBUILD` (makepkg runs with `--nodeps`), and `packaging/debian/build-deb.sh` installs the Debian ones with apt. The workflow keeps no list of its own |
| wlroots | `packaging/make-source-tarball.sh` runs `tools/fetch-wlroots.sh` itself, so a local build and a release build both get the wrap's revision in the source tarball, and the package build needs no network for it |
| Artifacts | the two packages only — `.pkg.tar.zst` and `.deb`, collected from `dist/`. No source archive: the packages are the release |
| Release | a tag drafts a GitHub release carrying both packages; publishing it stays a human step |

There is no CI beyond this: correctness is proven by `tools/check.sh` run
locally ([build-and-run.md](build-and-run.md)), and the workflow exists to
build and publish artifacts, not to gate commits.

## The session file

`wayland-canvas.desktop` (`Exec=wayland-canvas`, `DesktopNames=wayland-canvas;wlroots`)
is installed to `share/wayland-sessions`, which SDDM, GDM and LightDM list for
their Wayland sessions. greetd does not read session files; it starts whatever
command its config names (below).

## The default session

`wayland-canvas-session` has three commands — `status`, `set-default`,
`restore` — and a `--root` prefix so every rule is testable against a fake
root. It detects the display manager and changes only that manager's
configuration; on anything else it changes nothing and says how to start the
compositor (from a TTY, or picked at the login screen).

Detection: the `/etc/systemd/system/display-manager.service` symlink first;
without it, the configuration that exists only when a manager is in use, most
specific signal first: greetd's `config.toml`, an AccountsService user file
(GDM), lightdm's config, sddm's config.

What "the default" means per manager:

| Manager | set-default changes |
|---|---|
| SDDM | `Session` in `[Autologin]` of the config file that enables autologin (nothing when no autologin user is configured), and `Session` in `[Last]` of `/var/lib/sddm/state.conf` — the greeter's pre-selection — unless `RememberLastSession` is false |
| GDM | `Session` in `[User]` of `/var/lib/AccountsService/users/<user>` — the pre-selected and the automatic-login session; `<user>` is `--user`, else the sudo caller, else the configured autologin user, else the current user |
| LightDM | `autologin-session` in the config that enables autologin (value without the `.desktop` suffix), and `last-session` in `/var/lib/lightdm/.cache/lightdm-gtk-greeter-state`, the greeter's pre-selection |
| greetd | `command` in `[default_session]`, by what the command is (below), and `command` in `[initial_session]`, greetd's automatic login, whenever that section is present — the whole of it becomes `wayland-canvas`, as autologin does for SDDM and LightDM |

SDDM and GDM session values are the session **file name**
(`wayland-canvas.desktop`); LightDM and greetd name the session or command
without the suffix.

greetd has no session list; its default is a command, and what the command
is decides what `set-default` may change in it:

| The `[default_session]` command | set-default |
|---|---|
| names the session with a flag: `--cmd X`, `--cmd=X`, `-c X`, `--command X` or `--command=X`, as agreety, tuigreet and gtkgreet take it | only `X` becomes `wayland-canvas`; `X` may be a quoted string, and every other byte of the command stays |
| has no such flag, and `user` names a login account | it is a session started with no login screen: the whole command becomes `wayland-canvas` |
| anything else | a login screen that picks sessions from a list (regreet or gtkgreet in cage): untouched. The tool says the screen lists wayland-canvas and the session is picked there |

A login account has a uid in `/etc/passwd` of at least `UID_MIN` (from
`/etc/login.defs`, default 1000) and is not 65534. A missing `user` is
greetd's own greeter account, not a login account.

### The change journal

Every file `set-default` touches is recorded under
`/var/lib/wayland-canvas/session-default/` before it is changed: the whole
previous content as a blob, its mode, or its absence. `restore` writes each
blob back byte for byte — including the previous value when the session file
itself is missing — deletes files that were created, and removes directories
the tool created, deepest first and only when empty. `set-default` restores
any recorded default before applying, so running it twice is idempotent.
`restore` with nothing recorded is a no-op.

A display manager that is supported but offers nothing to change (SDDM with
no autologin and `RememberLastSession=false`, greetd without a
`[default_session]` command, or with a login screen that lists sessions and
no `[initial_session]`) is reported, not guessed at; the tool exits non-zero
and changes nothing.

## Install and uninstall

`tools/install.sh` detects the distro (`/etc/os-release`; `$OS_RELEASE`
overrides the file the tests read), builds — or takes, with `--package` — the
matching artifact, installs it with the system package manager, asks "Make
wayland-canvas the default session at login?" and runs
`wayland-canvas-session set-default` on yes; the question needs a terminal,
and without one the default is left unchanged. `--uninstall` restores the
default first and then removes the package; the packages' own removal hooks
run the same restore again, which is a no-op by then, so a plain
`pacman -R` or `apt remove` is equally clean.

Root is for the package manager and nothing else:

| Subject | Rule |
|---|---|
| Where root starts | the install or the removal only. The package is built by the user's own copy of `install.sh`, before it asks for root |
| The re-run through sudo | the root copy is given the step it has to do — `--package <artifact>` for an install, `--uninstall` for a removal — so an argument is never lost and nothing is built again as root. Run as root with no `--package`, `install.sh` says to run it as the user instead |
| Which artifact | the one `package.sh --arch` or `--deb` reports having built, for this distro's format, whatever else `dist/` holds |
| Building as root | `tools/package.sh` refuses, except with `--here` in the release container, where root is all there is. It never changes the owner of the checkout: only its own scratch directory and the output directory are handed to the unprivileged account makepkg runs as |
| Proof | the packaging suite drives both copies of `install.sh` against a stub `sudo`, a stub package manager and a stub `package.sh` that reports its package: the arguments reach the root copy, the root copy builds nothing, and a root `package.sh` without `--here` exits non-zero with the checkout untouched. `packaging/check-lock-pam.sh`, which both package builds run, finds `plugins/canvas.lock/plugin.json` under the package root, whatever the prefix, and fails unless the PAM service its `pamService` and `pamConfigDirectory` settings name is in the package; a missing, renamed or unreadable setting fails it naming the setting and the manifest. `packaging/check-remote-program.sh`, which both builds run as well, reads the program's name from the Remote page's own script, `plugins/canvas.remote/accounts.js`, under the package root, whatever the prefix, and fails unless an executable of that name is in a `bin` directory of the package; a missing or renamed script, a program the package lacks and one that cannot run each fail it naming what is wrong. The suite also holds the package definitions to naming the programs the remote desktops run: openssh and libsecret in the Arch `depends`, `openssh-client` and `libsecret-tools` in the Debian `Depends` |

## Cross-links

- [build-and-run.md](build-and-run.md) — the build the packages reuse.
- [repos.md](repos.md) — what is committed; the wlroots subproject rule the
  tarball follows.
- [../platform/cpp-standards.md](../platform/cpp-standards.md) — the C++26
  features that decide the Debian release.
