#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 ledit contributors
# SPDX-License-Identifier: GPL-2.0-or-later
#
# install.sh: install, upgrade, uninstall ledit (DECISIONS.md D-INST-1).
#
#   ./install.sh [install]      build and install (for your user, in ~/.local)
#   ./install.sh upgrade        install this version over an installed one, with
#                               a backup that is put back if anything fails
#   ./install.sh uninstall      remove exactly the files that were installed
#   ./install.sh status         what is installed, where, and whether it runs
#   ./install.sh help
#
# Options:
#   --prefix DIR        installation prefix (default: ~/.local; /usr/local with --system)
#   --system            install for all users (needs sudo; prefix /usr/local)
#   --deps-dir DIR      prefix of the pinned libraries (default: ~/.local/obsidianite-deps,
#                       /usr/local/lib/obsidianite-deps with --system)
#   --downloads DIR     sources of the pinned libraries (default: deps/downloads)
#   --offline           never download: use --downloads only
#   --no-packages       do not install distribution packages (only report them)
#   --with-tests        run the test suite before installing
#   --keep-build        keep the build directory
#   --purge             uninstall: also reset the settings and remove the user data
#   --purge-deps        uninstall: also remove the pinned libraries
#   --yes, -y           do not ask
#   --dry-run, -n       show what would be done, change nothing
#   --verbose, -v       show every command
#
# Every run is logged to ~/.cache/ledit/install-*.log. Nothing is
# sent anywhere: the only network access is the download of the pinned
# libraries from archive.ubuntu.com and files.pythonhosted.org (sha256
# verified, see deps.lock), and your package manager's own.

set -Eeuo pipefail
umask 022

APP=ledit
# the name before 1.4.0 (D-NAME-1): its installation is upgraded and removed
OLD_APP=gedit-obsidianite
SCHEMA=org.example.GeditObsidianite
SRC=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

# ---------------------------------------------------------------- options ---
CMD=install
PREFIX=
SYSTEM=0
DEPS=
DOWNLOADS=
OFFLINE=0
PACKAGES=1
TESTS=0
KEEP=0
PURGE=0
PURGE_DEPS=0
YES=0
DRY=0
VERBOSE=0

usage () { sed -n '5,31p' "$0" | sed 's/^# \{0,1\}//'; }

while [ $# -gt 0 ]; do
	case "$1" in
		install|upgrade|uninstall|status|help) CMD=$1 ;;
		--prefix) PREFIX=${2:?--prefix needs a directory}; shift ;;
		--prefix=*) PREFIX=${1#*=} ;;
		--system) SYSTEM=1 ;;
		--deps-dir) DEPS=${2:?--deps-dir needs a directory}; shift ;;
		--deps-dir=*) DEPS=${1#*=} ;;
		--downloads) DOWNLOADS=${2:?--downloads needs a directory}; shift ;;
		--downloads=*) DOWNLOADS=${1#*=} ;;
		--offline) OFFLINE=1 ;;
		--no-packages) PACKAGES=0 ;;
		--with-tests) TESTS=1 ;;
		--keep-build) KEEP=1 ;;
		--purge) PURGE=1 ;;
		--purge-deps) PURGE_DEPS=1 ;;
		-y|--yes) YES=1 ;;
		-n|--dry-run) DRY=1 ;;
		-v|--verbose) VERBOSE=1 ;;
		-h|--help) CMD=help ;;
		*) printf 'install.sh: unknown argument: %s (see ./install.sh help)\n' "$1" >&2; exit 2 ;;
	esac
	shift
done
[ "$CMD" = help ] && { usage; exit 0; }

# ---------------------------------------------------------------- output ---
if [ -t 1 ]; then B=$'\e[1m'; R=$'\e[31m'; G=$'\e[32m'; Y=$'\e[33m'; N=$'\e[0m'; else B='' R='' G='' Y='' N=''; fi
say () { printf '%s==>%s %s\n' "$B" "$N" "$*"; }
ok () { printf '%s  ✓%s %s\n' "$G" "$N" "$*"; }
warn () { printf '%s  !%s %s\n' "$Y" "$N" "$*" >&2; }
die () { printf '%sinstall.sh: %s%s\n' "$R" "$*" "$N" >&2; exit 1; }

# run CMD…: executes (or only shows with --dry-run)
run () {
	if [ "$DRY" = 1 ]; then
		printf '   [dry-run] %s\n' "$*" >&2
		return 0
	fi
	if [ "$VERBOSE" = 1 ]; then printf '   $ %s\n' "$*" >&2; fi
	"$@"
}

ask () {
	[ "$YES" = 1 ] && return 0
	[ -t 0 ] || die "$1 — run with --yes to confirm without a terminal"
	local a
	read -r -p "$1 [y/N] " a
	case "$a" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac
}

# --------------------------------------------------------------- context ---
if [ "$SYSTEM" = 1 ]; then
	PREFIX=${PREFIX:-/usr/local}
	DEPS=${DEPS:-/usr/local/lib/obsidianite-deps}
	SUDO=
	[ "$(id -u)" -eq 0 ] || SUDO=sudo
else
	if [ "$(id -u)" -eq 0 ] && [ -n "${SUDO_USER:-}" ]; then
		die "do not run with sudo; without it, it installs for you in ~/.local ($0 --system installs for all users and asks for sudo itself)"
	fi
	PREFIX=${PREFIX:-$HOME/.local}
	DEPS=${DEPS:-$HOME/.local/obsidianite-deps}
	SUDO=
fi
case "$PREFIX" in /*) ;; *) PREFIX=$(pwd)/$PREFIX ;; esac
case "$DEPS" in /*) ;; *) DEPS=$(pwd)/$DEPS ;; esac
PREFIX=${PREFIX%/}
DEPS=${DEPS%/}
DOWNLOADS=${DOWNLOADS:-$SRC/deps/downloads}
STATE_DIR=$PREFIX/share/$APP
MANIFEST=$STATE_DIR/install-manifest.txt
VERSION_FILE=$STATE_DIR/installed-version
OLD_STATE_DIR=$PREFIX/share/$OLD_APP
CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/$APP
VERSION=$(sed -n "s/^ *version: '\([^']*\)'.*/\1/p" "$SRC/meson.build" | head -n1)
[ -n "$VERSION" ] || die "cannot read the version from $SRC/meson.build"

mkdir -p "$CACHE"
LOG=$CACHE/install-$(date +%Y%m%d-%H%M%S).log
# keep the ten newest logs
find "$CACHE" -maxdepth 1 -name 'install-*.log' -printf '%T@ %p\n' 2> /dev/null | sort -rn |
	awk 'NR > 9 {sub(/^[^ ]+ /, ""); print}' | while IFS= read -r old; do rm -f -- "$old"; done
if [ "$DRY" = 0 ]; then
	exec > >(tee -a "$LOG") 2>&1
fi

# one run at a time
LOCK=${XDG_RUNTIME_DIR:-/tmp}/$APP-install-$(id -u).lock
exec 9> "$LOCK"
if command -v flock > /dev/null; then
	flock -n 9 || die "another install.sh is running (lock $LOCK)"
fi

STAGE=
BACKUP=
BUILD=
cleanup () {
	local rc=$?
	[ -n "$STAGE" ] && [ -d "$STAGE" ] && rm -rf -- "$STAGE"
	if [ -n "$BUILD" ] && [ -d "$BUILD" ] && [ "$KEEP" = 0 ] && [ $rc -eq 0 ]; then
		rm -rf -- "$BUILD"
	fi
	if [ $rc -ne 0 ] && [ "$DRY" = 0 ]; then
		printf '%sinstall.sh failed%s — the log is %s\n' "$R" "$N" "$LOG" >&2
	fi
}
trap cleanup EXIT
trap 'die "interrupted"' INT TERM

# ------------------------------------------------------------- utilities ---

# writable by us (or by sudo for --system)
as_owner () {
	if [ -n "$SUDO" ]; then run $SUDO "$@"; else run "$@"; fi
}

installed_version () {
	if [ -f "$VERSION_FILE" ]; then
		cat "$VERSION_FILE"
	elif [ -f "$OLD_STATE_DIR/installed-version" ]; then
		cat "$OLD_STATE_DIR/installed-version"
	elif [ -x "$PREFIX/bin/$APP" ] || [ -x "$PREFIX/bin/$OLD_APP" ]; then
		echo "unknown (installed without install.sh)"
	fi
}

# the manifest of the installed version: this name's, or the one before the
# rename (1.4.0); empty when there is none
installed_manifest () {
	if [ -f "$MANIFEST" ]; then
		echo "$MANIFEST"
	elif [ -f "$OLD_STATE_DIR/install-manifest.txt" ]; then
		echo "$OLD_STATE_DIR/install-manifest.txt"
	fi
}

# Homebrew/Linuxbrew must not leak into the build (D-BUILD-10)
clean_env () {
	# shellcheck source=ci/host-env.sh
	. "$SRC/ci/host-env.sh"
	unset LD_PRELOAD CFLAGS CXXFLAGS LDFLAGS CPPFLAGS 2> /dev/null || true
}

# ----------------------------------------------------------- distribution ---

PM=
detect_distro () {
	local id='' like=''
	if [ -r /etc/os-release ]; then
		# shellcheck disable=SC1091
		id=$(. /etc/os-release && echo "${ID:-}")
		like=$(. /etc/os-release && echo "${ID_LIKE:-}")
	fi
	case " $id $like " in
		*" debian "*|*" ubuntu "*) PM=apt ;;
		*" fedora "*|*" rhel "*|*" centos "*) PM=dnf ;;
		*" arch "*) PM=pacman ;;
		*" suse "*|*" opensuse "*) PM=zypper ;;
	esac
	if [ -z "$PM" ]; then
		for p in apt-get dnf pacman zypper; do
			command -v $p > /dev/null && { PM=${p%-get}; break; }
		done
	fi
	say "system: ${id:-unknown} (${like:-–}), package manager: ${PM:-none found}"
}

# The package of one requirement. Only what is missing is installed (1.7.2):
# naming packages that are already there makes apt upgrade them, which fails
# when a third-party archive has a newer version of only some of them.
package_for () {
	local col
	case "$PM" in apt) col=2 ;; dnf) col=3 ;; pacman) col=4 ;; zypper) col=5 ;; *) return 0 ;; esac
	awk -v r="$1" -v c="$col" '$1 == r {print $c}' << 'EOT'
cc                        build-essential               gcc                             base-devel                 gcc
ninja                     ninja-build                   ninja-build                     ninja                      ninja
cmake                     cmake                         cmake                           cmake                      cmake
pkg-config                pkg-config                    pkgconf-pkg-config              pkgconf                    pkg-config
msgfmt                    gettext                       gettext                         gettext                    gettext-tools
curl                      curl                          curl                            curl                       curl
patch                     patch                         patch                           patch                      patch
xz                        xz-utils                      xz                              xz                         xz
python3                   python3                       python3                         python                     python3
python3-packaging         python3-packaging             python3-packaging               python-packaging           python3-packaging
glib-compile-schemas      libglib2.0-dev                glib2-devel                     glib2                      glib2-devel
gtk+-3.0                  libgtk-3-dev                  gtk3-devel                      gtk3                       gtk3-devel
pangocairo                libgtk-3-dev                  gtk3-devel                      gtk3                       gtk3-devel
libpeas-gtk-1.0           libpeas-dev                   libpeas1-devel                  libpeas                    libpeas-devel
gspell-1                  libgspell-1-dev               gspell-devel                    gspell                     gspell-devel
libhandy-1                libhandy-1-dev                libhandy-devel                  libhandy                   libhandy-devel
libxml-2.0                libxml2-dev                   libxml2-devel                   libxml2                    libxml2-devel
icu-uc                    libicu-dev                    libicu-devel                    icu                        libicu-devel
gsettings-desktop-schemas gsettings-desktop-schemas-dev gsettings-desktop-schemas-devel gsettings-desktop-schemas  gsettings-desktop-schemas-devel
fontconfig                libfontconfig-dev             fontconfig-devel                fontconfig                 fontconfig-devel
libsecret-1               libsecret-1-dev               libsecret-devel                 libsecret                  libsecret-devel
libgcrypt                 libgcrypt20-dev               libgcrypt-devel                 libgcrypt                  libgcrypt-devel
libffi                    libffi-dev                    libffi-devel                    libffi                     libffi-devel
libpcre2-8                libpcre2-dev                  pcre2-devel                     pcre2                      pcre2-devel
zlib                      zlib1g-dev                    zlib-devel                      zlib                       zlib-devel
mount                     libmount-dev                  libmount-devel                  util-linux-libs            libmount-devel
EOT
}

# what the build needs, checked directly (whatever the distribution): one
# requirement per line, its name first
missing_requirements () {
	local c p m=() pc=${PKG_CONFIG:-pkg-config} mods
	for c in cc ninja cmake pkg-config msgfmt curl patch xz python3 glib-compile-schemas; do
		command -v $c > /dev/null || m+=("$c")
	done
	mods=('gtk+-3.0 >= 3.24' libpeas-gtk-1.0 'gspell-1 >= 1.0' 'libhandy-1 >= 1.6' libxml-2.0
		icu-uc 'gsettings-desktop-schemas >= 42' fontconfig pangocairo
		'libsecret-1 >= 0.20' 'libgcrypt >= 1.8')
	if command -v "$pc" > /dev/null; then
		# an older GLib: ci/build-deps.sh builds its own, which needs these
		"$pc" --exists 'glib-2.0 >= 2.78' 2> /dev/null ||
			mods+=(libffi 'libpcre2-8 >= 10.32' zlib mount)
	fi
	for p in "${mods[@]}"; do
		"$pc" --exists "$p" 2> /dev/null || m+=("$p")
	done
	python3 -c 'import packaging' 2> /dev/null || m+=(python3-packaging)
	[ ${#m[@]} -eq 0 ] || printf '%s\n' "${m[@]}"
}

install_packages () {
	local missing r line pkgs=()
	missing=$(missing_requirements)
	if [ -z "$missing" ]; then
		ok "build requirements present"
		return 0
	fi
	warn "missing: ${missing//$'\n'/, }"
	[ -n "$PM" ] || die "install the requirements listed in README.md (Building), then run again"
	while read -r r _; do
		line=$(package_for "$r")
		case " ${pkgs[*]} " in *" $line "*) ;; *) pkgs+=("$line") ;; esac
	done <<< "$missing"
	local cmd=()
	case "$PM" in
		apt) cmd=(apt-get install -y --no-install-recommends) ;;
		dnf) cmd=(dnf install -y) ;;
		pacman) cmd=(pacman -S --needed --noconfirm) ;;
		zypper) cmd=(zypper --non-interactive install) ;;
	esac
	if [ "$PACKAGES" = 0 ]; then
		die "missing build requirements; install them with: sudo ${cmd[*]} ${pkgs[*]}"
	fi
	say "packages to install: ${pkgs[*]}"
	ask "Install them with your package manager (sudo $PM)?" ||
		die "missing build requirements; install them with: sudo ${cmd[*]} ${pkgs[*]}"
	local s=(sudo)
	[ "$(id -u)" -eq 0 ] && s=()
	if [ "$PM" = apt ]; then
		# one unreachable archive need not stop the installation
		run "${s[@]}" apt-get update || warn "apt-get update reported errors; continuing with the known package lists"
	fi
	if ! run "${s[@]}" "${cmd[@]}" "${pkgs[@]}"; then
		if [ "$PM" = apt ]; then
			warn "apt could not install: ${pkgs[*]} (its reason is above)."
			warn "Often a held package or a third-party archive (PPA) is the cause; see:"
			warn "    apt-mark showhold; apt-cache policy ${pkgs[*]}"
			warn "The ready-made .deb of ledit needs no build packages."
		fi
		die "the build requirements could not be installed; nothing of $APP was changed"
	fi
	missing=$(missing_requirements)
	[ -z "$missing" ] || [ "$DRY" = 1 ] || die "still missing after the installation: ${missing//$'\n'/, }"
}

# ----------------------------------------------------------- dependencies ---

# deps.lock and the patches of the libraries: a change rebuilds them
# (1.7.1: before, a changed patch with the same versions was not applied)
deps_stamp () {
	cat "$SRC/deps.lock" "$SRC"/deps/patches/*.patch 2> /dev/null | sha256sum | cut -d' ' -f1
}

# the libraries in DEPS have the versions of deps.lock
deps_match () {
	[ -f "$DEPS/obsidianite-env.sh" ] || return 1
	(
		# shellcheck disable=SC1091
		. "$DEPS/obsidianite-env.sh" > /dev/null 2>&1 || exit 1
		pc=${PKG_CONFIG:-pkg-config}
		chk () { # pc-name lock-name
			local v
			v=$(awk -v n="$2" '$1 == n {print $2}' "$SRC/deps.lock")
			[ -n "$v" ] && [ "$("$pc" --modversion "$1" 2> /dev/null)" = "$v" ]
		}
		chk libgedit-gtksourceview-300 libgedit-gtksourceview &&
		chk libgedit-tepl-6 libgedit-tepl &&
		chk libgedit-amtk-5 libgedit-amtk &&
		chk libgedit-gfls-1 libgedit-gfls &&
		"$pc" --exists libcmark-gfm &&
		command -v meson > /dev/null &&
		[ "$(meson --version 2> /dev/null)" = "$(awk '$1 == "meson" {print $2}' "$SRC/deps.lock")" ]
	)
}

ensure_deps () {
	local stamp
	stamp=$(deps_stamp)
	if [ -f "$DEPS/.deps-stamp" ] && [ "$(cat "$DEPS/.deps-stamp")" = "$stamp" ] && deps_match; then
		ok "pinned libraries up to date in $DEPS"
		return 0
	fi
	if [ -f "$DEPS/obsidianite-env.sh" ]; then
		say "the pinned libraries or their patches changed: building them again (once)"
	fi
	say "building the pinned libraries into $DEPS (about 5 minutes)"
	local mode=
	if [ "$OFFLINE" = 1 ]; then
		mode=--offline
	fi
	# the space for the build: about 1.5 GB
	local avail
	avail=$(df -Pk "$SRC" 2> /dev/null | awk 'NR==2 {print $4}')
	if [ -n "$avail" ] && [ "$avail" -lt 1500000 ]; then
		warn "less than 1.5 GB free next to the sources ($((avail / 1024)) MB)"
	fi
	if [ -n "$SUDO" ]; then
		as_owner mkdir -p "$DEPS"
		as_owner chown "$(id -u):$(id -g)" "$DEPS"
	fi
	run "$SRC/ci/build-deps.sh" "$DEPS" $mode "$DOWNLOADS"
	if [ "$DRY" != 1 ]; then
		printf '%s\n' "$stamp" > "$DEPS/.deps-stamp"
		rm -f "$DEPS/.deps-lock-sha256"
	fi
	ok "pinned libraries built"
}

# ------------------------------------------------------------------ build ---

# one configure + build attempt with extra meson options; 0 on success
build_attempt () {
	(
		# shellcheck disable=SC1091
		. "$DEPS/obsidianite-env.sh" || exit 1
		cd "$SRC" || exit 1
		# a pip-installed setuptools must not replace the distutils that
		# g-ir-scanner imports (Python <= 3.11)
		export SETUPTOOLS_USE_DISTUTILS=stdlib
		rm -rf -- "$BUILD"
		# shellcheck disable=SC2086
		CFLAGS="$OBS_CFLAGS" LDFLAGS="$OBS_LDFLAGS" meson setup "$BUILD" --prefix="$PREFIX" \
			--buildtype=release -Db_pie=true -Dgtk_doc=false $OBS_MESON_ARGS "$@" \
			> "$CACHE/meson-setup.log" 2>&1 || { tail -n 40 "$CACHE/meson-setup.log"; exit 1; }
		ninja -C "$BUILD" || exit 1
		if [ "$TESTS" = 1 ]; then
			meson test -C "$BUILD" --no-suite gui --no-suite lazy --print-errorlogs || exit 1
		fi
		exit 0
	)
}

# GObject introspection data is optional (nothing in the application uses
# it): leave it out where g-ir-scanner is broken
gir_works () {
	(
		# shellcheck disable=SC1091
		. "$DEPS/obsidianite-env.sh" > /dev/null 2>&1
		export SETUPTOOLS_USE_DISTUTILS=stdlib
		command -v g-ir-scanner > /dev/null && g-ir-scanner --version > /dev/null 2>&1
	)
}

# the help pages are built with itstool (a Python program)
itstool_works () {
	command -v itstool > /dev/null && itstool --version > /dev/null 2>&1
}

build () {
	BUILD=$CACHE/build-$VERSION
	say "building $APP $VERSION"
	if [ "$DRY" = 1 ]; then
		run meson setup "$BUILD" --prefix="$PREFIX" --buildtype=release
		run ninja -C "$BUILD"
		return 0
	fi
	local extra=()
	if ! gir_works; then
		warn "g-ir-scanner does not work here: building without introspection data"
		extra+=(-Dintrospection=false)
	fi
	if ! itstool_works; then
		warn "itstool does not work here: building without the help pages"
		extra+=(-Duser_documentation=false)
	fi
	if build_attempt -Db_lto=true "${extra[@]}"; then
		ok "built in $BUILD"
		return 0
	fi
	# second attempt with the parts that depend most on the system left out
	warn "the build failed; trying again without link-time optimisation, introspection data and help pages"
	if build_attempt -Db_lto=false -Dintrospection=false -Duser_documentation=false; then
		ok "built in $BUILD (without LTO, introspection data and help pages)"
		return 0
	fi
	die "the build failed (see $LOG)"
}

# stage the installation and list its files (relative to the prefix)
stage () {
	STAGE=$(mktemp -d "${TMPDIR:-/tmp}/$APP-stage.XXXXXX")
	(
		# shellcheck disable=SC1091
		. "$DEPS/obsidianite-env.sh"
		DESTDIR=$STAGE meson install -C "$BUILD" --no-rebuild --quiet
	) > "$CACHE/meson-install.log" 2>&1 || { tail -n 30 "$CACHE/meson-install.log"; die "staging failed"; }
	[ -d "$STAGE$PREFIX" ] || die "staging produced nothing in $STAGE$PREFIX"
	( cd "$STAGE$PREFIX" && find . \( -type f -o -type l \) | sed 's|^\./||' | LC_ALL=C sort ) > "$STAGE/.manifest"
	[ -s "$STAGE/.manifest" ] || die "empty installation"
	{ cat "$STAGE/.manifest"; echo "share/$APP/install-manifest.txt"; echo "share/$APP/installed-version"; } |
		LC_ALL=C sort -u > "$STAGE/.manifest.full"
	ok "$(wc -l < "$STAGE/.manifest") files staged"
}

# The launcher icon follows the desktop's color scheme (D-ICON-3, D-ICON-7):
# its links point at the dark logo on a dark desktop, else at the light logo. The
# program does the same at start and when the scheme changes.
launcher_icon () {
	local share=$PREFIX/share variant=light scheme='' theme='' f ext
	if command -v gsettings > /dev/null; then
		scheme=$(gsettings get org.gnome.desktop.interface color-scheme 2> /dev/null || true)
		theme=$(gsettings get org.gnome.desktop.interface gtk-theme 2> /dev/null || true)
	fi
	case "$scheme" in *prefer-dark*) variant=dark ;; esac
	case "$(printf '%s' "$theme" | tr '[:upper:]' '[:lower:]')" in *dark*) variant=dark ;; esac
	for f in "$share"/icons/hicolor/*/apps/org.example.GeditObsidianite.png \
	         "$share"/icons/hicolor/scalable/apps/org.example.GeditObsidianite.svg; do
		[ -L "$f" ] || continue
		case "$(readlink "$f")" in org.example.GeditObsidianite-dark.*|org.example.GeditObsidianite-light.*) ;; *) continue ;; esac
		ext=${f##*.}
		as_owner ln -sfn "org.example.GeditObsidianite-$variant.$ext" "$f"
	done
}

# links made by the program in the user's icon folder for an installation
# for all users (D-ICON-3), when that installation goes
remove_icon_overrides () {
	local f t
	for f in "${XDG_DATA_HOME:-$HOME/.local/share}"/icons/hicolor/*/apps/org.example.GeditObsidianite.png \
	         "${XDG_DATA_HOME:-$HOME/.local/share}"/icons/hicolor/scalable/apps/org.example.GeditObsidianite.svg; do
		[ -L "$f" ] || continue
		t=$(readlink "$f")
		case "$t" in "$PREFIX"/share/icons/hicolor/*) run rm -f -- "$f" ;; esac
	done
}

# the caches the desktop reads
post_install () {
	local share=$PREFIX/share
	launcher_icon || true
	if [ -d "$share/glib-2.0/schemas" ] && command -v glib-compile-schemas > /dev/null; then
		as_owner glib-compile-schemas "$share/glib-2.0/schemas"
	fi
	if [ -d "$share/icons/hicolor" ] && command -v gtk-update-icon-cache > /dev/null; then
		as_owner gtk-update-icon-cache -q -t -f "$share/icons/hicolor" || true
	fi
	if [ -d "$share/applications" ] && command -v update-desktop-database > /dev/null; then
		as_owner update-desktop-database -q "$share/applications" || true
	fi
}

# copy the staged files into the prefix; a file is replaced as a whole
copy_stage () {
	local f
	while IFS= read -r f; do
		local dst=$PREFIX/$f
		as_owner mkdir -p "$(dirname "$dst")"
		if [ -L "$STAGE$PREFIX/$f" ]; then
			as_owner ln -sfn "$(readlink "$STAGE$PREFIX/$f")" "$dst"
		else
			as_owner install -m "$(stat -c %a "$STAGE$PREFIX/$f")" "$STAGE$PREFIX/$f" "$dst.obs-new"
			as_owner mv -f "$dst.obs-new" "$dst"
		fi
	done < "$STAGE/.manifest"
	as_owner mkdir -p "$STATE_DIR"
	if [ "$DRY" = 0 ]; then
		as_owner install -m 0644 "$STAGE/.manifest.full" "$MANIFEST"
		printf '%s\n' "$VERSION" > "$STAGE/.version"
		as_owner install -m 0644 "$STAGE/.version" "$VERSION_FILE"
	fi
}

# a path of a manifest must stay inside the prefix
safe_rel () {
	case "$1" in
		''|/*|*'..'*) return 1 ;;
	esac
	return 0
}

# removes the files of a manifest that are not in @keep (a file, may be empty)
remove_listed () {
	local list=$1 keep=${2:-/dev/null} f n=0
	while IFS= read -r f; do
		safe_rel "$f" || { warn "skipping unsafe path in the manifest: $f"; continue; }
		grep -qxF -- "$f" "$keep" && continue
		if [ -e "$PREFIX/$f" ] || [ -L "$PREFIX/$f" ]; then
			as_owner rm -f -- "$PREFIX/$f"
			n=$((n + 1))
		fi
	done < "$list"
	# empty directories left behind (never the prefix's own top directories)
	while IFS= read -r f; do
		local d
		d=$(dirname "$PREFIX/$f")
		while [ "$d" != "$PREFIX" ] && [ "${d#"$PREFIX"/}" != "$d" ]; do
			case "${d#"$PREFIX"/}" in bin|lib|lib64|libexec|include|share|share/man|share/man/man1|share/applications|share/icons|share/icons/hicolor|share/metainfo|share/glib-2.0|share/glib-2.0/schemas|share/locale|share/dbus-1|share/dbus-1/services|share/help|share/gir-1.0) break ;; esac
			as_owner rmdir -- "$d" 2> /dev/null || break
			d=$(dirname "$d")
		done
	done < "$list"
	echo "$n"
}

# The file list of an installation made without install.sh ("meson install",
# 1.0.x). Every installed path carries the application's name; inside
# share/ledit, which with the prefix ~/.local is also the user's
# data directory (plugins, styles, metadata), only the files the build
# installs are listed, never the user's own.
legacy_manifest () {
	local out=$1
	(
		set +e +o pipefail
		cd "$PREFIX" || exit 0
		for d in bin libexec include share/applications share/metainfo share/dbus-1/services \
		         share/glib-2.0/schemas share/icons/hicolor share/locale share/man/man1 share/help \
		         share/gtk-doc/html lib/pkgconfig lib/*/pkgconfig lib64/pkgconfig; do
			[ -d "$d" ] || continue
			find "$d" \( -type f -o -type l \) \( -path "*$OLD_APP*" -o -path "*GeditObsidianite*" \) -print 2> /dev/null
		done
		# private libraries, plugins, typelib: lib[64][/<triplet>]/ledit/…
		for d in lib/$OLD_APP lib/*/$OLD_APP lib64/$OLD_APP; do
			[ -d "$d" ] && find "$d" \( -type f -o -type l \) -print 2> /dev/null
		done
		for f in "share/$OLD_APP/gir-1.0/Gedit-3.0.gir" "share/$OLD_APP/styles/obsidianite.xml" \
		         "share/$OLD_APP/plugins/modelines/language-mappings"; do
			{ [ -e "$f" ] || [ -L "$f" ]; } && echo "$f"
		done
		for f in "$SRC"/data/fonts/*; do
			[ -e "share/$OLD_APP/fonts/${f##*/}" ] && echo "share/$OLD_APP/fonts/${f##*/}"
		done
		exit 0
	) | sed 's|^\./||' | LC_ALL=C sort -u > "$out"
	echo "share/$OLD_APP/install-manifest.txt" >> "$out"
	echo "share/$OLD_APP/installed-version" >> "$out"
}

backup () {
	local list=$1
	BACKUP=$CACHE/backup-$(installed_version | tr -c 'A-Za-z0-9._\n-' '_')-$(date +%Y%m%d-%H%M%S).tar
	say "backing up the installed files to $BACKUP"
	if [ "$DRY" = 1 ]; then
		return 0
	fi
	( cd "$PREFIX" && while IFS= read -r f; do
		safe_rel "$f" && { [ -e "$f" ] || [ -L "$f" ]; } && printf '%s\0' "$f"
	done < "$list" | tar --null -T - -cf "$BACKUP" ) || die "backup failed"
	ok "backup: $(tar -tf "$BACKUP" | wc -l) files"
}

rollback () {
	[ -n "$BACKUP" ] && [ -f "$BACKUP" ] || return 0
	warn "rolling back to the backup $BACKUP"
	if [ -f "$STAGE/.manifest.full" ]; then
		remove_listed "$STAGE/.manifest.full" > /dev/null || true
	fi
	as_owner tar -xf "$BACKUP" -C "$PREFIX" || warn "the rollback failed; restore $BACKUP into $PREFIX by hand"
	post_install || true
}

verify () {
	[ "$DRY" = 1 ] && return 0
	local out
	if out=$(env -u GTK_THEME "$PREFIX/bin/$APP" --version 2>&1); then
		ok "runs: $out"
	else
		warn "$PREFIX/bin/$APP --version failed: $out"
		return 1
	fi
	# a real start with your settings, up to a window that is not shown
	# (1.7.3: "--version" alone missed a crash that depended on a setting)
	if [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ] &&
	   { [ "$(id -u)" -ne 0 ] || [ -z "${SUDO_USER:-}" ]; }; then
		local rc=0
		out=$(LEDIT_START_CHECK=1 timeout 60 "$PREFIX/bin/$APP" 2>&1) || rc=$?
		if [ $rc -eq 0 ]; then
			ok "starts with your settings"
		elif [ $rc -ge 128 ]; then
			warn "$APP crashes when it starts (exit status $rc): ${out:-no message}"
			return 1
		else
			warn "the start could not be checked (exit status $rc): ${out:-no message}"
		fi
	fi
	# the bundled fonts and the schema
	[ -f "$PREFIX/share/$APP/fonts/Rubik-VariableFont_wght.ttf" ] || { warn "fonts missing"; return 1; }
	[ -f "$PREFIX/share/glib-2.0/schemas/gschemas.compiled" ] || { warn "compiled schemas missing"; return 1; }
	return 0
}

path_hint () {
	case ":$PATH:" in
		*":$PREFIX/bin:"*) ;;
		*) warn "$PREFIX/bin is not on your PATH; start $APP from the applications menu, or log out and in once" ;;
	esac
}

# ---------------------------------------------------------------- commands ---

cmd_status () {
	local v
	v=$(installed_version)
	say "$APP in $PREFIX"
	if [ -z "$v" ]; then
		echo "  not installed (this source: $VERSION)"
		return 0
	fi
	echo "  installed version: $v (this source: $VERSION)"
	[ -f "$MANIFEST" ] && echo "  files: $(wc -l < "$MANIFEST") (manifest $MANIFEST)"
	echo "  pinned libraries: $DEPS $( [ -f "$DEPS/obsidianite-env.sh" ] && echo '(present)' || echo '(missing)')"
	if [ -x "$PREFIX/bin/$APP" ]; then
		"$PREFIX/bin/$APP" --version 2>&1 | sed 's/^/  runs: /' || echo "  does not start"
	fi
}

cmd_install () {
	local upgrade=$1
	local prev
	prev=$(installed_version)
	if [ -n "$prev" ] && [ "$upgrade" = 0 ]; then
		say "$APP $prev is installed in $PREFIX: upgrading to $VERSION"
		upgrade=1
	fi
	if [ "$upgrade" = 1 ] && [ -z "$prev" ]; then
		say "nothing installed in $PREFIX: installing"
		upgrade=0
	fi
	[ -n "$SUDO" ] && { ask "Install for all users into $PREFIX with sudo?" || exit 1; }
	clean_env
	detect_distro
	install_packages
	ensure_deps
	build
	if [ "$DRY" = 1 ]; then
		run meson install -C "$BUILD" --destdir STAGE
		run install-files-into "$PREFIX"
		return 0
	fi
	stage

	local old_list=
	if [ "$upgrade" = 1 ]; then
		old_list=$CACHE/previous-manifest.txt
		if [ -n "$(installed_manifest)" ]; then
			cp "$(installed_manifest)" "$old_list"
		else
			# installed by "meson install" (1.0.x)
			legacy_manifest "$old_list"
		fi
		LC_ALL=C sort -u "$old_list" "$STAGE/.manifest" > "$CACHE/backup-list.txt"
		backup "$CACHE/backup-list.txt"
	fi

	say "installing into $PREFIX"
	trap 'rollback; die "the installation failed and was rolled back"' ERR
	copy_stage
	if [ -n "$old_list" ]; then
		local gone
		gone=$(remove_listed "$old_list" "$STAGE/.manifest.full")
		[ "$gone" = 0 ] || ok "$gone files of $prev removed"
	fi
	post_install
	trap - ERR
	if ! verify; then
		[ "$upgrade" = 1 ] && rollback
		die "the installed program does not start (see $LOG)"
	fi
	ok "$APP $VERSION installed in $PREFIX"
	if command -v pgrep > /dev/null && { pgrep -x "$APP" || pgrep -x "$OLD_APP"; } > /dev/null 2>&1; then
		warn "$APP is running: quit it (all windows) and start it again to use $VERSION"
	fi
	if [ -n "$BACKUP" ]; then
		echo "  the previous version is kept in $BACKUP"
		# keep the two newest backups
		find "$CACHE" -maxdepth 1 -name 'backup-*.tar' -printf '%T@ %p\n' 2> /dev/null | sort -rn |
			awk 'NR > 2 {sub(/^[^ ]+ /, ""); print}' | while IFS= read -r old; do rm -f -- "$old"; done
	fi
	path_hint
}

cmd_uninstall () {
	local v list
	v=$(installed_version)
	[ -n "$v" ] || { say "$APP is not installed in $PREFIX"; [ "$PURGE_DEPS" = 1 ] || return 0; }
	if [ -n "$v" ]; then
		if [ -n "$(installed_manifest)" ]; then
			list=$CACHE/uninstall-manifest.txt
			cp "$(installed_manifest)" "$list"
		else
			warn "no manifest (installed without install.sh): removing the files named after $APP"
			list=$CACHE/uninstall-manifest.txt
			legacy_manifest "$list"
		fi
		ask "Remove $APP $v ($(wc -l < "$list") files) from $PREFIX?" || exit 1
		local n
		n=$(remove_listed "$list")
		[ "$PREFIX/share" = "${XDG_DATA_HOME:-$HOME/.local/share}" ] || remove_icon_overrides
		post_install
		ok "$n files removed"
	fi
	if [ "$PURGE" = 1 ]; then
		if ask "Also reset the settings and remove the user data of $APP?"; then
			if command -v gsettings > /dev/null && gsettings list-schemas 2> /dev/null | grep -qx "$SCHEMA"; then
				run gsettings reset-recursively "$SCHEMA" || true
			elif command -v dconf > /dev/null; then
				run dconf reset -f "/org/example/GeditObsidianite/" || true
			fi
			run rm -rf -- "${XDG_CONFIG_HOME:-$HOME/.config}/$APP" "${XDG_DATA_HOME:-$HOME/.local/share}/$APP" \
				"${XDG_CONFIG_HOME:-$HOME/.config}/$OLD_APP" "${XDG_DATA_HOME:-$HOME/.local/share}/$OLD_APP"
			ok "settings and user data removed"
		fi
	fi
	if [ "$PURGE_DEPS" = 1 ] && [ -d "$DEPS" ]; then
		[ -f "$DEPS/obsidianite-env.sh" ] || die "$DEPS does not look like the pinned libraries; not removed"
		ask "Remove the pinned libraries in $DEPS?" && as_owner rm -rf -- "$DEPS" && ok "pinned libraries removed"
	fi
}

say "$APP $VERSION: $CMD (prefix $PREFIX)$( [ "$DRY" = 1 ] && echo ', dry run')"
case "$CMD" in
	install) cmd_install 0 ;;
	upgrade) cmd_install 1 ;;
	uninstall) cmd_uninstall ;;
	status) cmd_status ;;
esac
