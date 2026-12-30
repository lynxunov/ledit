#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# T-SES-1 (1.7.0): runs test-gui-session's phases with one home, in a D-Bus
# session with an unlocked keyring (gnome-keyring), the last one without.
set -eu
bin=$1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export HOME="$work/home" XDG_STATE_HOME="$work/state" XDG_DATA_HOME="$work/data" \
       XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache" OBS_SESSION_TEST_DIR="$work/files"
mkdir -p "$HOME" "$OBS_SESSION_TEST_DIR"
printf 'disk A\nsecond\n' > "$OBS_SESSION_TEST_DIR/a.txt"
printf 'b1\nb2 line\n' > "$OBS_SESSION_TEST_DIR/b.txt"
printf 'disk C\n' > "$OBS_SESSION_TEST_DIR/c.txt"
if ! command -v gnome-keyring-daemon >/dev/null || ! command -v dbus-run-session >/dev/null; then
	echo "SKIP: gnome-keyring-daemon or dbus-run-session missing"
	exit 77
fi
dbus-run-session -- sh -eu -c '
	printf test | gnome-keyring-daemon --unlock --components=secrets >/dev/null
	"$1" 1
	printf "changed on disk\n" > "$OBS_SESSION_TEST_DIR/c.txt"
	"$1" 2
	"$1" 3
' sh "$bin"
# no keyring (no session bus at all for libsecret)
rm -rf "$XDG_STATE_HOME"
DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent/bus "$bin" 4
