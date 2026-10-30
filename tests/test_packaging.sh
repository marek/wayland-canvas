#!/usr/bin/env bash
# Packaging suite: the default-session tool against fake roots, one per
# supported display manager; the install flow against stub sudo and package
# managers; package.sh against stub builds; every tool's --help;
# tools/version.sh on scratch repositories; check-lock-pam.sh and
# check-remote-program.sh on scratch package roots; the programs the packages
# run by name, in their run-time dependencies. Every check prints a PASS/FAIL
# line; the script exits non-zero if any check failed. No check installs
# anything, builds anything or runs a real sudo. Fake roots and stubs live
# under $CANVAS_TMP (default: the repo's git-ignored tmp/).
set -uo pipefail

T=$(cd "$(dirname "$0")" && pwd -P)
REPO=$(dirname "$T")
TOOL=$REPO/packaging/wayland-canvas-session
S=${CANVAS_TMP:-$REPO/tmp}/packaging-test

passes=0
fails=0

check() { # check <name> <cmd...> — passes when the command succeeds
	local name=$1
	shift
	if "$@" >/dev/null 2>&1; then
		echo "PASS $name"
		passes=$((passes + 1))
	else
		echo "FAIL $name"
		fails=$((fails + 1))
	fi
}

run_check() { # run_check <name> <regex> <cmd...> — passes when the command succeeds and its output matches
	local name=$1 want=$2
	shift 2
	if "$@" >"$S/out" 2>&1 && grep -q "$want" "$S/out"; then
		echo "PASS $name"
		passes=$((passes + 1))
	else
		echo "FAIL $name"
		fails=$((fails + 1))
	fi
}

restore_and_diff() { # restore_and_diff <root-dir> <pristine-dir> [tool args...]
	local r=$1 pristine=$2
	shift 2
	"$TOOL" "$@" --root "$r" restore && diff -r "$r" "$pristine"
}

same_tree() {
	diff -r "$1" "$2"
}

fails_with() { # fails_with <cmd...>: succeeds when the command fails
	! "$@"
}

has_line() { # has_line <file> <regex>
	grep -q "$2" "$1"
}

root() { # root <name> — a fresh fake root, echoed
	local r=$S/$1
	rm -rf "$r"
	mkdir -p "$r"
	printf '%s\n' "$r"
}

rm -rf "$S"
mkdir -p "$S"

r=$(root sddm)
mkdir -p "$r/etc/sddm.conf.d" "$r/var/lib/sddm"
printf '[Autologin]\nUser=marek\nSession=hyprland.desktop\n' >"$r/etc/sddm.conf.d/autologin.conf"
printf '[General]\nRememberLastUser=true\nRememberLastSession=true\n' >"$r/etc/sddm.conf.d/general.conf"
printf '[Last]\nUser=marek\nSession=hyprland-uwsm.desktop\n' >"$r/var/lib/sddm/state.conf"
cp -a "$r" "$S/sddm.pristine"

run_check "sddm status names the display manager" 'display manager: sddm' \
	"$TOOL" --root "$r" status
run_check "sddm status shows the previous default" 'autologin: user marek, session hyprland.desktop' \
	"$TOOL" --root "$r" status

check "sddm set-default exits 0" "$TOOL" --root "$r" set-default
check "sddm autologin session switched" has_line "$r/etc/sddm.conf.d/autologin.conf" '^Session=wayland-canvas\.desktop$'
check "sddm remembered session switched" has_line "$r/var/lib/sddm/state.conf" '^Session=wayland-canvas\.desktop$'
check "sddm journal exists" test -f "$r/var/lib/wayland-canvas/session-default/journal"

check "sddm restore exits 0" "$TOOL" --root "$r" restore
check "sddm restore is byte-identical" same_tree "$r" "$S/sddm.pristine"
check "sddm restore removes the state tree" test ! -e "$r/var/lib/wayland-canvas"

check "sddm restore with nothing recorded is a no-op" "$TOOL" --root "$r" restore
check "sddm second restore still byte-identical" same_tree "$r" "$S/sddm.pristine"

"$TOOL" --root "$r" set-default >/dev/null 2>&1
cp -a "$r" "$S/sddm.once"
"$TOOL" --root "$r" set-default >/dev/null 2>&1
check "sddm repeated set-default is idempotent" same_tree "$r" "$S/sddm.once"
check "sddm idempotent run keeps the switched session" has_line "$r/etc/sddm.conf.d/autologin.conf" '^Session=wayland-canvas\.desktop$'

r=$(root sddm-autologin-only)
mkdir -p "$r/etc/sddm.conf.d"
printf '[Autologin]\nUser=marek\n' >"$r/etc/sddm.conf.d/autologin.conf"
printf '[General]\nRememberLastSession=false\n' >"$r/etc/sddm.conf.d/general.conf"
cp -a "$r" "$S/sddm-autologin-only.pristine"

check "sddm autologin-only set-default exits 0" "$TOOL" --root "$r" set-default
check "sddm autologin-only Session line added" has_line "$r/etc/sddm.conf.d/autologin.conf" '^Session=wayland-canvas\.desktop$'
check "sddm autologin-only remembered session untouched" test ! -e "$r/var/lib/sddm/state.conf"
check "sddm autologin-only restore is byte-identical" restore_and_diff "$r" "$S/sddm-autologin-only.pristine"

r=$(root sddm-missing-previous)
mkdir -p "$r/etc/sddm.conf.d"
printf '[Autologin]\nUser=marek\n' >"$r/etc/sddm.conf.d/autologin.conf"
cp -a "$r" "$S/sddm-missing-previous.pristine"

check "sddm missing-previous set-default exits 0" "$TOOL" --root "$r" set-default
check "sddm missing-previous state file created" has_line "$r/var/lib/sddm/state.conf" '^Session=wayland-canvas\.desktop$'
check "sddm missing-previous restore is byte-identical" restore_and_diff "$r" "$S/sddm-missing-previous.pristine"
check "sddm missing-previous created dirs are gone" test ! -e "$r/var/lib/sddm"

r=$(root gdm)
mkdir -p "$r/var/lib/AccountsService/users"
printf '[User]\nSession=gnome\nXSession=gnome\nSystemAccount=false\n' >"$r/var/lib/AccountsService/users/marek"
cp -a "$r" "$S/gdm.pristine"

run_check "gdm status names the display manager" 'display manager: gdm' \
	"$TOOL" --root "$r" --user marek status
check "gdm set-default exits 0" "$TOOL" --root "$r" --user marek set-default
check "gdm session switched" has_line "$r/var/lib/AccountsService/users/marek" '^Session=wayland-canvas\.desktop$'
check "gdm other keys untouched" has_line "$r/var/lib/AccountsService/users/marek" '^XSession=gnome$'
check "gdm restore is byte-identical" restore_and_diff "$r" "$S/gdm.pristine" --user marek

# gdm: the autologin user is picked up when --user is not given
r=$(root gdm-autologin)
mkdir -p "$r/etc/gdm3" "$r/var/lib/AccountsService/users"
printf '[daemon]\nAutomaticLoginEnable=true\nAutomaticLogin=karel\n' >"$r/etc/gdm3/custom.conf"
printf '[User]\nSession=gnome\n' >"$r/var/lib/AccountsService/users/karel"
cp -a "$r" "$S/gdm-autologin.pristine"

check "gdm autologin user inferred without --user" env SUDO_USER= "$TOOL" --root "$r" set-default
check "gdm inferred user's session switched" has_line "$r/var/lib/AccountsService/users/karel" '^Session=wayland-canvas\.desktop$'
check "gdm autologin restore is byte-identical" restore_and_diff "$r" "$S/gdm-autologin.pristine" --user karel

# gdm: user file missing before set-default
r=$(root gdm-missing)
mkdir -p "$r/var/lib/AccountsService/users"
printf '[User]\nSession=gnome\n' >"$r/var/lib/AccountsService/users/greeter"
cp -a "$r" "$S/gdm-missing.pristine"
check "gdm missing user file created then restored" env TOOL="$TOOL" ROOT="$r" bash -c '
	"$TOOL" --root "$ROOT" --user marek set-default &&
	grep -q "^Session=wayland-canvas.desktop$" "$ROOT/var/lib/AccountsService/users/marek" &&
	"$TOOL" --root "$ROOT" --user marek restore &&
	diff -r "$ROOT" "$(dirname "$ROOT")/gdm-missing.pristine"'

r=$(root lightdm)
mkdir -p "$r/etc/lightdm" "$r/var/lib/lightdm/.cache"
printf '[Seat:*]\nautologin-user=marek\n' >"$r/etc/lightdm/lightdm.conf"
printf '[greeter]\nlast-session=gnome\n' >"$r/var/lib/lightdm/.cache/lightdm-gtk-greeter-state"
cp -a "$r" "$S/lightdm.pristine"

run_check "lightdm status names the display manager" 'display manager: lightdm' \
	"$TOOL" --root "$r" status
check "lightdm set-default exits 0" "$TOOL" --root "$r" set-default
check "lightdm autologin session switched" has_line "$r/etc/lightdm/lightdm.conf" '^autologin-session=wayland-canvas$'
check "lightdm remembered session switched" has_line "$r/var/lib/lightdm/.cache/lightdm-gtk-greeter-state" '^last-session=wayland-canvas$'
check "lightdm restore is byte-identical" restore_and_diff "$r" "$S/lightdm.pristine"

r=$(root greetd)
mkdir -p "$r/etc/greetd"
printf '[terminal]\nvt = 1\n\n[default_session]\ncommand = "agreety --cmd sway"\nuser = "greeter"\n' >"$r/etc/greetd/config.toml"
cp -a "$r" "$S/greetd.pristine"

run_check "greetd status names the display manager" 'display manager: greetd' \
	"$TOOL" --root "$r" status
check "greetd set-default keeps the greeter, switches its --cmd" env TOOL="$TOOL" ROOT="$r" bash -c '
	"$TOOL" --root "$ROOT" set-default &&
	grep -q "^command = \"agreety --cmd wayland-canvas\"$" "$ROOT/etc/greetd/config.toml"'
check "greetd restore is byte-identical" restore_and_diff "$r" "$S/greetd.pristine"

# greetd: what a fake root's config.toml (on stdin) holds, as a fresh root
greetd_root() { # greetd_root <name>
	local r
	r=$(root "$1")
	mkdir -p "$r/etc/greetd"
	cat >"$r/etc/greetd/config.toml"
	printf '%s\n' "$r"
}

file_is() { # file_is <file> <content> — whole content, trailing newlines aside
	test "$(cat "$1")" = "$2"
}

# set-default writes exactly <expected> and restore gives the root back byte for byte
greetd_rewrites() { # greetd_rewrites <name> <root> <expected config.toml>
	cp -a "$2" "$S/$1.pristine"
	check "$1: set-default exits 0" "$TOOL" --root "$2" set-default
	check "$1: only the session changed" file_is "$2/etc/greetd/config.toml" "$3"
	check "$1: restore is byte-identical" restore_and_diff "$2" "$S/$1.pristine"
}

# set-default exits 1 saying the login screen lists wayland-canvas, and changes nothing
greetd_untouched() { # greetd_untouched <name> <root>
	cp -a "$2" "$S/$1.pristine"
	run_check "$1: set-default exits 1 and says the screen lists wayland-canvas" 'lists wayland-canvas' \
		env bash -c '"$1" --root "$2" set-default; test $? -eq 1' shell "$TOOL" "$2"
	check "$1: nothing changed" same_tree "$2" "$S/$1.pristine"
	check "$1: no state recorded" test ! -e "$2/var/lib/wayland-canvas"
}

passwd_text='root:x:0:0::/root:/bin/bash
greeter:x:976:976::/var/lib/greeter:/usr/bin/nologin
marek:x:1000:1000::/home/marek:/bin/bash
karel:x:600:600::/home/karel:/bin/bash
nobody:x:65534:65534::/:/usr/bin/nologin
'

r=$(greetd_root greetd-tuigreet <<'EOF'
[terminal]
vt = 1

[default_session]
command = "tuigreet --cmd sway --remember --time"
user = "greeter"
EOF
)
greetd_rewrites greetd-tuigreet "$r" '[terminal]
vt = 1

[default_session]
command = "tuigreet --cmd wayland-canvas --remember --time"
user = "greeter"'

r=$(greetd_root greetd-cmd-equals <<'EOF'
[default_session]
command = "agreety --cmd=sway"
user = "greeter"
EOF
)
greetd_rewrites greetd-cmd-equals "$r" '[default_session]
command = "agreety --cmd=wayland-canvas"
user = "greeter"'

r=$(greetd_root greetd-short-flag <<'EOF'
[default_session]
command = "agreety -c sway"
user = "greeter"
EOF
)
greetd_rewrites greetd-short-flag "$r" '[default_session]
command = "agreety -c wayland-canvas"
user = "greeter"'

r=$(greetd_root greetd-command-equals <<'EOF'
[default_session]
command = "gtkgreet --command=sway --style /etc/greetd/gtkgreet.css"
user = "greeter"
EOF
)
greetd_rewrites greetd-command-equals "$r" '[default_session]
command = "gtkgreet --command=wayland-canvas --style /etc/greetd/gtkgreet.css"
user = "greeter"'

r=$(greetd_root greetd-quoted <<'EOF'
[default_session]
command = "cage -s -- gtkgreet --command 'sway --unsupported-gpu'"
user = "greeter"
EOF
)
greetd_rewrites greetd-quoted "$r" '[default_session]
command = "cage -s -- gtkgreet --command wayland-canvas"
user = "greeter"'

# a quoted value that holds the flag's own name is one word
r=$(greetd_root greetd-quoted-flag <<'EOF'
[default_session]
command = "cage -s -- gtkgreet --command 'sway --cmd x -c y' --style /etc/greetd/gtkgreet.css"
user = "greeter"
EOF
)
greetd_rewrites greetd-quoted-flag "$r" '[default_session]
command = "cage -s -- gtkgreet --command wayland-canvas --style /etc/greetd/gtkgreet.css"
user = "greeter"'

# TOML escapes are read and written back: " and \ keep their meaning
r=$(greetd_root greetd-escapes <<'EOF'
[default_session]
command = "tuigreet --greeting \"back\\slash\" --cmd \"sway --unsupported-gpu\" --time"
user = "greeter"
EOF
)
greetd_rewrites greetd-escapes "$r" '[default_session]
command = "tuigreet --greeting \"back\\slash\" --cmd wayland-canvas --time"
user = "greeter"'

r=$(greetd_root greetd-literal-string <<'EOF'
[default_session]
command = 'tuigreet --cmd sway --time'
user = "greeter"
EOF
)
greetd_rewrites greetd-literal-string "$r" '[default_session]
command = "tuigreet --cmd wayland-canvas --time"
user = "greeter"'

# a login screen that lists sessions stays as it is
r=$(greetd_root greetd-list-greeter <<'EOF'
[default_session]
command = "cage -s -- regreet"
user = "greeter"
EOF
)
greetd_untouched greetd-list-greeter "$r"

# no user: greetd's own greeter account, not a login account
r=$(greetd_root greetd-bare <<'EOF'
[default_session]
command = "sway"
EOF
)
greetd_untouched greetd-bare "$r"

# a session started with no login screen: the whole command, for a login account
r=$(greetd_root greetd-session-user <<'EOF'
[default_session]
command = "sway --unsupported-gpu"
user = "marek"
EOF
)
mkdir -p "$r/etc"
printf '%s' "$passwd_text" >"$r/etc/passwd"
greetd_rewrites greetd-session-user "$r" '[default_session]
command = "wayland-canvas"
user = "marek"'

r=$(greetd_root greetd-system-user <<'EOF'
[default_session]
command = "sway"
user = "greeter"
EOF
)
mkdir -p "$r/etc"
printf '%s' "$passwd_text" >"$r/etc/passwd"
greetd_untouched greetd-system-user "$r"

r=$(greetd_root greetd-nobody <<'EOF'
[default_session]
command = "sway"
user = "nobody"
EOF
)
mkdir -p "$r/etc"
printf '%s' "$passwd_text" >"$r/etc/passwd"
greetd_untouched greetd-nobody "$r"

r=$(greetd_root greetd-unknown-user <<'EOF'
[default_session]
command = "sway"
user = "stranger"
EOF
)
mkdir -p "$r/etc"
printf '%s' "$passwd_text" >"$r/etc/passwd"
greetd_untouched greetd-unknown-user "$r"

# UID_MIN comes from login.defs
r=$(greetd_root greetd-uid-min <<'EOF'
[default_session]
command = "sway"
user = "karel"
EOF
)
mkdir -p "$r/etc"
printf '%s' "$passwd_text" >"$r/etc/passwd"
printf '# UID_MIN 1000\nUID_MIN\t\t500\nUID_MAX 60000\n' >"$r/etc/login.defs"
greetd_rewrites greetd-uid-min "$r" '[default_session]
command = "wayland-canvas"
user = "karel"'

r=$(greetd_root greetd-uid-min-default <<'EOF'
[default_session]
command = "sway"
user = "karel"
EOF
)
mkdir -p "$r/etc"
printf '%s' "$passwd_text" >"$r/etc/passwd"
greetd_untouched greetd-uid-min-default "$r"

# the automatic login is a session too: both sections are set
r=$(greetd_root greetd-initial <<'EOF'
[initial_session]
command = "sway"
user = "marek"

[default_session]
command = "tuigreet --cmd sway"
user = "greeter"
EOF
)
greetd_rewrites greetd-initial "$r" '[initial_session]
command = "wayland-canvas"
user = "marek"

[default_session]
command = "tuigreet --cmd wayland-canvas"
user = "greeter"'
run_check "greetd status shows the initial session" 'initial session command: sway' \
	"$TOOL" --root "$r" status

# with a list-based login screen, the automatic login alone is the change
r=$(greetd_root greetd-initial-list <<'EOF'
[default_session]
command = "cage -s -- regreet"
user = "greeter"

[initial_session]
command = "sway"
user = "marek"
EOF
)
greetd_rewrites greetd-initial-list "$r" '[default_session]
command = "cage -s -- regreet"
user = "greeter"

[initial_session]
command = "wayland-canvas"
user = "marek"'

# a value the tool cannot read back is never rewritten
r=$(greetd_root greetd-unreadable <<'EOF'
[default_session]
command = "tuigreet\t--cmd sway"
user = "greeter"
EOF
)
cp -a "$r" "$S/greetd-unreadable.pristine"
run_check "greetd-unreadable: set-default exits 1 and rewrites nothing it cannot read" 'does not rewrite' \
	env bash -c '"$1" --root "$2" set-default; test $? -eq 1' shell "$TOOL" "$r"
check "greetd-unreadable: nothing changed" same_tree "$r" "$S/greetd-unreadable.pristine"

r=$(root unknown)
cp -a "$r" "$S/unknown.pristine"
run_check "unknown display manager set-default fails and explains" 'start wayland-canvas from a TTY' \
	env bash -c '"$1" --root "$2" set-default; test $? -eq 1' shell "$TOOL" "$r"
check "unknown display manager changed nothing" same_tree "$r" "$S/unknown.pristine"
check "unknown display manager created no state" test ! -e "$r/var/lib"

I=$S/install
export CANVAS_IT=$I
mkdir -p "$I/bin" "$I/repo/tools" "$I/repo/dist"
cp "$REPO/tools/install.sh" "$REPO/tools/lib.sh" "$I/repo/tools/"

# package.sh here records the format it was asked for, leaves an artifact of
# it in dist/ and says so as the real one does: no check in this file builds
# anything
cat >"$I/repo/tools/package.sh" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" >>"$CANVAS_IT/built"
d=$(cd "$(dirname "$0")/../dist" && pwd -P)
echo "build chatter that is not a package"
case $* in
	*--deb*) f=$d/wayland-canvas_9.9.9_amd64.deb ;;
	*) f=$d/wayland-canvas-9.9.9-1-x86_64.pkg.tar.zst ;;
esac
: >"$f"
echo "package.sh: built $f"
STUB

# sudo here records the root copy's command line and runs nothing
cat >"$I/bin/sudo" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$*" >>"$CANVAS_IT/sudo"
STUB

# a second PATH whose id says root drives the same script as the root copy
mkdir -p "$I/rootbin"
cat >"$I/rootbin/id" <<'STUB'
#!/usr/bin/env bash
[ "$*" = "-u" ] && { echo 0; exit 0; }
exec /usr/bin/id "$@"
STUB

for p in pacman apt-get dpkg-query wayland-canvas-session; do
	cat >"$I/bin/$p" <<'STUB'
#!/usr/bin/env bash
printf '%s %s\n' "$(basename "$0")" "$*" >>"$CANVAS_IT/ran"
case "$(basename "$0") $*" in
	'pacman -Qi wayland-canvas') exit 0 ;;
	'dpkg-query'*) echo 'install ok installed'; exit 0 ;;
esac
exit 0
STUB
done
chmod +x "$I/bin"/* "$I/rootbin"/* "$I/repo/tools"/*.sh

printf 'ID=arch\n' >"$I/arch-release"
printf 'ID=debian\n' >"$I/debian-release"

run_install() { # run_install <os-release> <extra PATH entries...> -- <args...>
	local os=$1
	shift
	: >"$I/sudo"
	: >"$I/ran"
	: >"$I/built"
	rm -f "$I/repo/dist"/*
	env PATH="$I/bin:$PATH" OS_RELEASE="$I/$os-release" \
		"$I/repo/tools/install.sh" "$@" >"$I/out" 2>&1
}

# the user's copy builds, then hands the artifact to the root copy
run_install arch
check "install builds as the user" grep -q -- '--arch' "$I/built"
check "install hands --package to the root copy" grep -q -- "--package $I/repo/dist/wayland-canvas-9.9.9-1-x86_64.pkg.tar.zst" "$I/sudo"
check "install runs no package manager as the user" test ! -s "$I/ran"

# --uninstall survives the re-run as well
run_install arch --uninstall
check "uninstall reaches the root copy with its argument" grep -q -- '--uninstall' "$I/sudo"
check "uninstall builds nothing" test ! -s "$I/built"

# the root copy installs what it was given and builds nothing
: >"$I/repo/dist/given.pkg.tar.zst"
: >"$I/sudo"
: >"$I/ran"
: >"$I/built"
env PATH="$I/rootbin:$I/bin:$PATH" OS_RELEASE="$I/arch-release" \
	"$I/repo/tools/install.sh" --package "$I/repo/dist/given.pkg.tar.zst" >"$I/out" 2>&1
check "the root copy installs the package it was given" grep -q -- "pacman -U $I/repo/dist/given.pkg.tar.zst" "$I/ran"
check "the root copy builds nothing" test ! -s "$I/built"
check "the root copy does not call sudo again" test ! -s "$I/sudo"
check "the default session is left alone without a terminal" grep -q 'default session is unchanged' "$I/out"

# a root run with nothing to install says to run it as the user
: >"$I/built"
env PATH="$I/rootbin:$I/bin:$PATH" OS_RELEASE="$I/arch-release" \
	"$I/repo/tools/install.sh" >"$I/out" 2>&1
check "a root run without a package refuses" grep -q 'run install.sh as yourself' "$I/out"
check "a root run without a package builds nothing" test ! -s "$I/built"

# dist/ holding newer packages of both formats: the one package.sh reports is
# taken, not a guess by format or age
for f in debian:--deb:'\.deb' arch:--arch:'\.pkg\.tar\.zst'; do
	IFS=: read -r distro flag suffix <<<"$f"
	rm -f "$I/repo/dist"/*
	: >"$I/repo/dist/stale-9.0.0-1-x86_64.pkg.tar.zst"
	: >"$I/repo/dist/stale_9.0.0_amd64.deb"
	touch -d '+1 hour' "$I/repo/dist"/stale*
	: >"$I/sudo"
	env PATH="$I/bin:$PATH" OS_RELEASE="$I/$distro-release" \
		"$I/repo/tools/install.sh" >"$I/out" 2>&1
	check "a $distro install takes what package.sh built" grep -q -- "--package $I/repo/dist/wayland-canvas.*9\.9\.9.*$suffix\$" "$I/sudo"
	check "a $distro install builds with $flag" grep -qx -- "$flag" "$I/built"
done

# a package.sh that reports nothing is an error, not a search of dist/
cat >"$I/repo/tools/package.sh" <<'STUB'
#!/usr/bin/env bash
echo "built nothing worth reporting"
STUB
: >"$I/sudo"
run_check "a package.sh that reports no package fails the install" 'reported no package' \
	fails_with env PATH="$I/bin:$PATH" OS_RELEASE="$I/arch-release" "$I/repo/tools/install.sh"
check "and nothing reaches the root copy" test ! -s "$I/sudo"

P=$S/package
mkdir -p "$P/repo/tools"
cp "$REPO/tools/package.sh" "$REPO/tools/lib.sh" "$P/repo/tools/"
cat >"$P/repo/tools/package-arch.sh" <<'STUB'
#!/usr/bin/env bash
printf 'built\n' >>"$CANVAS_IT/built-as-root"
STUB
chmod +x "$P/repo/tools"/*.sh
cp -a "$P/repo" "$P/pristine"

run_check "package.sh as root without --here refuses" 'refusing to build as root' \
	env PATH="$I/rootbin:$I/bin:$PATH" CANVAS_IT="$I" bash -c '"$1" --arch "$2"; test $? -ne 0' shell \
	"$P/repo/tools/package.sh" "$P/out"
check "package.sh as root built nothing" test ! -e "$I/built-as-root"
check "package.sh as root left the checkout as it was" same_tree "$P/repo" "$P/pristine"

# package.sh passes the builds' output through and ends with a line for each
# package they say they built
B=$S/built
mkdir -p "$B/repo/tools" "$B/bin"
cp "$REPO/tools/package.sh" "$REPO/tools/lib.sh" "$REPO/tools/version.sh" "$B/repo/tools/"
printf '9.9.9\n' >"$B/repo/VERSION"
printf '#!/usr/bin/env bash\nexit 0\n' >"$B/bin/makepkg"
cat >"$B/repo/tools/package-arch.sh" <<'STUB'
#!/usr/bin/env bash
echo "arch build chatter"
echo "package-arch.sh: built $1/wayland-canvas-9.9.9-1-x86_64.pkg.tar.zst"
STUB
cat >"$B/repo/tools/package-deb.sh" <<'STUB'
#!/usr/bin/env bash
echo "deb build chatter"
echo "package-deb.sh: built ${*: -1}/wayland-canvas_9.9.9_amd64.deb"
STUB
chmod +x "$B/bin/makepkg" "$B/repo/tools"/*.sh
run_check "package.sh names the package of each format it built" \
	"^package.sh: built $B/out/wayland-canvas-9.9.9-1-x86_64.pkg.tar.zst\$" \
	env PATH="$B/bin:$PATH" CANVAS_TMP="$B/tmp" "$B/repo/tools/package.sh" "$B/out"
check "and the .deb" grep -q "^package.sh: built $B/out/wayland-canvas_9.9.9_amd64.deb\$" "$S/out"
check "and the builds' own output went through" grep -q '^arch build chatter$' "$S/out"
check "and nothing but the lines of the packages follows the version" \
	test "$(sed -n '/^package.sh: wayland-canvas /,$p' "$S/out" | grep -vc '^package.sh: ')" = 0
check "and its scratch log is gone" test -z "$(find "$B/tmp" -name 'package-output.*')"
printf '#!/usr/bin/env bash\necho "arch build chatter"\nexit 3\n' >"$B/repo/tools/package-arch.sh"
run_check "a failed build fails package.sh and names no package" '^arch build chatter$' \
	fails_with env PATH="$B/bin:$PATH" CANVAS_TMP="$B/tmp" "$B/repo/tools/package.sh" --arch "$B/out"
check "package.sh reported nothing built after the failure" bash -c '! grep -q "built" "$1"' shell "$S/out"

header_of() { # header_of <script> — the leading comment block, without its #
	sed -n '2,${/^#/!q;s/^# \{0,1\}//;p}' "$1"
}
for tool in "$REPO"/tools/*.sh "$TOOL"; do
	[ "$(basename "$tool")" = lib.sh ] && continue
	check "$(basename "$tool") --help prints its header" bash -c '
		out=$("$1" --help) && [ "$out" = "$2" ] && ! grep -q "pipefail" <<<"$out"' shell "$tool" "$(header_of "$tool")"
done

V=$S/version
mkdir -p "$V/repo/tools" "$V/tarball/tools"
cp "$REPO/tools/version.sh" "$REPO/tools/lib.sh" "$V/repo/tools/"
cp "$REPO/tools/version.sh" "$REPO/tools/lib.sh" "$V/tarball/tools/"
vgit() {
	git -C "$V/repo" -c user.name=scratch -c user.email=scratch@invalid \
		-c commit.gpgsign=false -c tag.gpgsign=false "$@"
}
vhash() { git -C "$V/repo" rev-parse --short=7 HEAD; }
vgit init -q
vgit commit -q --allow-empty -m one
run_check "version.sh: no tag behind the commit" "^0\.0\.0\.r1\.g$(vhash)\$" "$V/repo/tools/version.sh"
vgit tag v1.2.3
run_check "version.sh: a tagged commit is its tag" '^1\.2\.3$' "$V/repo/tools/version.sh"
vgit tag v1.2.10
run_check "version.sh: two tags on one commit, the higher" '^1\.2\.10$' "$V/repo/tools/version.sh"
vgit commit -q --allow-empty -m two
vgit commit -q --allow-empty -m three
run_check "version.sh: past a tag, <tag>.r<commits>.g<hash>" "^1\.2\.10\.r2\.g$(vhash)\$" "$V/repo/tools/version.sh"
vgit tag v2.0-rc1
run_check "version.sh: a tag pacman cannot take fails" 'is not a version' \
	fails_with "$V/repo/tools/version.sh"
# the tarball sits inside this checkout's tmp/, as a package build's does:
# the enclosing checkout's tags are not its version
printf '3.4.5\n' >"$V/tarball/VERSION"
run_check "version.sh: a tree with no git of its own reads VERSION" '^3\.4\.5$' "$V/tarball/tools/version.sh"
rm "$V/tarball/VERSION"
run_check "version.sh: neither a checkout nor a tarball fails" 'no git checkout' \
	fails_with "$V/tarball/tools/version.sh"

# check-lock-pam.sh finds the lock plugin's manifest under the package root by
# its plugin-relative path, and reads the service from the manifest's settings
LP=$REPO/packaging/check-lock-pam.sh
L=$S/lockpam
lock_pkg() { # lock_pkg <name> <prefix> — a package root with the real manifest under <prefix>
	local r=$L/$1
	rm -rf "$r"
	mkdir -p "$r$2/plugins/canvas.lock" "$r/etc/pam.d"
	cp "$REPO/plugins/canvas.lock/plugin.json" "$r$2/plugins/canvas.lock/"
	echo "$r"
}
lp=$(lock_pkg shipped /usr/share/wayland-canvas)
touch "$lp/etc/pam.d/wayland-canvas"
run_check "check-lock-pam.sh: the shipped manifest and service pass" 'is in the package' "$LP" "$lp"
lp=$(lock_pkg prefix /opt/canvas/share)
touch "$lp/etc/pam.d/wayland-canvas"
run_check "check-lock-pam.sh: no prefix is hard-coded" 'is in the package' "$LP" "$lp"
lp=$(lock_pkg noservice /usr/share/wayland-canvas)
run_check "check-lock-pam.sh: a service file the package lacks fails" 'does not install' \
	fails_with "$LP" "$lp"
lp=$(lock_pkg setting /usr/share/wayland-canvas)
sed -i 's|"/etc/pam.d"|"/usr/lib/pam.d"|' "$lp/usr/share/wayland-canvas/plugins/canvas.lock/plugin.json"
mkdir -p "$lp/usr/lib/pam.d"
touch "$lp/usr/lib/pam.d/wayland-canvas"
run_check "check-lock-pam.sh: the directory comes from the manifest" '/usr/lib/pam.d/wayland-canvas is in' "$LP" "$lp"
lp=$(lock_pkg none /usr/share/wayland-canvas)
rm -r "$lp/usr/share/wayland-canvas/plugins"
run_check "check-lock-pam.sh: no manifest fails" 'found 0' fails_with "$LP" "$lp"
lp=$(lock_pkg two /usr/share/wayland-canvas)
mkdir -p "$lp/usr/lib/wayland-canvas/plugins/canvas.lock"
cp "$lp/usr/share/wayland-canvas/plugins/canvas.lock/plugin.json" "$lp/usr/lib/wayland-canvas/plugins/canvas.lock/"
run_check "check-lock-pam.sh: two manifests fail" 'found 2' fails_with "$LP" "$lp"
lp=$(lock_pkg renamed /usr/share/wayland-canvas)
touch "$lp/etc/pam.d/wayland-canvas"
sed -i 's|"pamService"|"pamName"|' "$lp/usr/share/wayland-canvas/plugins/canvas.lock/plugin.json"
run_check "check-lock-pam.sh: a renamed key names the key and the manifest" 'plugin.json has no string setting pamService' \
	fails_with "$LP" "$lp"
lp=$(lock_pkg broken /usr/share/wayland-canvas)
printf '{ not json' >"$lp/usr/share/wayland-canvas/plugins/canvas.lock/plugin.json"
run_check "check-lock-pam.sh: a manifest that does not parse fails without a traceback" 'cannot read' \
	fails_with "$LP" "$lp"
lacks() { # lacks <regex> <file>
	! grep -q "$1" "$2"
}
check "check-lock-pam.sh: the unreadable-manifest message has no traceback" lacks Traceback "$S/out"

# check-remote-program.sh reads the program's name from the Remote page's own
# script and finds it in a bin directory of the package root, whatever the prefix
RP=$REPO/packaging/check-remote-program.sh
R=$S/remoteprogram
remote_pkg() { # remote_pkg <name> <prefix> — a package root with the real page script and the program under <prefix>
	local r=$R/$1
	rm -rf "$r"
	mkdir -p "$r$2/share/wayland-canvas/plugins/canvas.remote" "$r$2/bin"
	cp "$REPO/plugins/canvas.remote/accounts.js" "$r$2/share/wayland-canvas/plugins/canvas.remote/"
	printf '#!/bin/sh\n' >"$r$2/bin/wayland-canvas-remote"
	chmod 755 "$r$2/bin/wayland-canvas-remote"
	echo "$r"
}
rp=$(remote_pkg shipped /usr)
run_check "check-remote-program.sh: the page's program in the package passes" 'wayland-canvas-remote is in the package' "$RP" "$rp"
rp=$(remote_pkg prefix /opt/canvas)
run_check "check-remote-program.sh: no prefix is hard-coded" 'is in the package' "$RP" "$rp"
rp=$(remote_pkg missing /usr)
rm "$rp/usr/bin/wayland-canvas-remote"
run_check "check-remote-program.sh: a program the package lacks fails" 'wayland-canvas-remote, which the package does not install' \
	fails_with "$RP" "$rp"
rp=$(remote_pkg unrunnable /usr)
chmod 644 "$rp/usr/bin/wayland-canvas-remote"
run_check "check-remote-program.sh: a program that cannot run fails" 'does not install' fails_with "$RP" "$rp"
rp=$(remote_pkg renamed /usr)
sed -i 's|^var program = "wayland-canvas-remote"|var program = "wayland-canvas-remote-two"|' \
	"$rp/usr/share/wayland-canvas/plugins/canvas.remote/accounts.js"
run_check "check-remote-program.sh: the name comes from the page" 'wayland-canvas-remote-two, which the package does not install' \
	fails_with "$RP" "$rp"
rp=$(remote_pkg nameless /usr)
sed -i 's|^var program = |var command = |' "$rp/usr/share/wayland-canvas/plugins/canvas.remote/accounts.js"
run_check "check-remote-program.sh: a page that names no program fails" 'has no line var program' fails_with "$RP" "$rp"
rp=$(remote_pkg nopage /usr)
rm -r "$rp/usr/share/wayland-canvas/plugins"
run_check "check-remote-program.sh: no page script fails" 'found 0' fails_with "$RP" "$rp"
rp=$(remote_pkg twopages /usr)
mkdir -p "$rp/opt/plugins/canvas.remote"
cp "$rp/usr/share/wayland-canvas/plugins/canvas.remote/accounts.js" "$rp/opt/plugins/canvas.remote/"
run_check "check-remote-program.sh: two page scripts fail" 'found 2' fails_with "$RP" "$rp"

# The programs the remote desktops run by name are no library any list of
# linked libraries finds, so the package definitions name them: ssh for Remote
# Login, and secret-tool, which the Remote page runs, for the keyring
arch_depends() { bash -c 'source "$1" && printf "%s\n" "${depends[@]}"' _ "$REPO/packaging/PKGBUILD"; }
lists_arch_dependency() { arch_depends | grep -qx -- "$1"; }
check "PKGBUILD: depends on openssh, whose ssh reaches the Mac" lists_arch_dependency openssh
check "PKGBUILD: depends on libsecret, whose secret-tool keeps the passwords" lists_arch_dependency libsecret
check "control: Depends names openssh-client" has_line "$REPO/packaging/debian/control" '^Depends:.*[ ,]openssh-client\(,\|$\)'
check "control: Depends names libsecret-tools" has_line "$REPO/packaging/debian/control" '^Depends:.*[ ,]libsecret-tools\(,\|$\)'

echo "$passes passed, $fails failed"
rm -rf "$S"
[ "$fails" -eq 0 ]
