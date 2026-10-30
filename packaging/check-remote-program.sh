#!/usr/bin/env bash
# check-remote-program.sh <package-root> — fails the package build unless the
# package installs the session program the Remote page starts by name: without
# it Connect and Test start nothing.
set -euo pipefail

root=${1:?usage: check-remote-program.sh <package-root>}
# the package ships the plugins folder under its own prefix, whichever it is
page_script=plugins/canvas.remote/accounts.js

# no process substitution: the Debian root filesystem this runs in has no /dev/fd
found=$(find "$root" -type f -path "*/$page_script")
count=0
[ -z "$found" ] || count=$(printf '%s\n' "$found" | wc -l)
if [ "$count" -ne 1 ]; then
	echo "check-remote-program.sh: expected one $page_script in the package, found $count${found:+: ${found//$'\n'/ }}" >&2
	exit 1
fi

# the program's name is the page's own, read by every part of it: a rename must stop the build
program=$(sed -n 's/^var program = "\([^"]*\)".*/\1/p' "$found")
[ -n "$program" ] || {
	echo "check-remote-program.sh: $page_script has no line var program = \"...\"" >&2
	exit 1
}

installed=$(find "$root" -type f -perm -u+x -path "*/bin/$program")
[ -n "$installed" ] || {
	echo "check-remote-program.sh: the Remote page starts $program, which the package does not install" >&2
	exit 1
}
echo "check-remote-program.sh: the Remote page's $program is in the package"
