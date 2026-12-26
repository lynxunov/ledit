# gedit-obsidianite

An unofficial fork of the [gedit](https://gedit-text-editor.org/) 51.1 text
editor for Linux. It keeps gedit's features and adds:

- a **Markdown live preview inside the editor** that looks like Obsidian's
  live preview: headings, emphasis, inline code, links, lists with hanging
  indents, task boxes (click to toggle), quotes and callouts, rules, tables
  drawn as a grid and **edited in place** (click a cell or move into the
  table: the cell is edited over the drawn table; <kbd>Tab</kbd> /
  <kbd>Shift</kbd>+<kbd>Tab</kbd> next/previous cell, <kbd>Tab</kbd> in the
  last cell adds a row, <kbd>Enter</kbd>/arrows move between rows,
  <kbd>Esc</kbd> leaves the table), code blocks with highlighting and a copy button, front
  matter as a Properties panel, `==highlights==` (also colored: `==🔴…==`), `[[wikilinks]]`, `#tags`,
  `%%comments%%`, inline HTML with `style="…"` and `<style>` CSS, local
  images, and LaTeX (`$…$`, `$$…$$`) typeset with the bundled KaTeX fonts.
  The markup is hidden except on the line with the cursor and on selected
  lines, which show the Markdown source; a link shows its `[…](…)` source,
  and a bullet or task box its marker, only while the cursor touches it, and
  nothing is revealed while you select with the mouse (only when you let go). The **Source** button in the header
  bar (or View → *Markdown Source Mode*,
  <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>M</kbd> or
  <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>M</kbd>) shows the plain source in the
  same view. A click on a link puts the cursor into it (and shows its
  source); <kbd>Ctrl</kbd>+click opens it. The rendered Markdown can use its
  own font (Preferences → Font & Colors → *Markdown Preview*; Rubik by
  default), the file name can be shown as a title (off by default), and a
  *High contrast* option makes text, markup and borders brighter. The file itself is never
  changed by the preview, except when you click a task box or edit a table
  cell;
- a fast **read-only view for very large files** (from 32 MiB or 500 000
  lines), with find, go to line and an *Open Editable Copy* action;
- the dark **Obsidianite theme** (on by default), modelled on the Obsidian
  theme of the same name. It is a color scheme like the others: pick it, or
  any other scheme, in Preferences → Font & Colors, or use View → *Theme*
  (*Obsidianite*, *Follow System*, *Light*, *Dark*).

The program is `gedit-obsidianite`, the application id is
`org.example.GeditObsidianite` (placeholder). Its settings and data are
separate from gedit's. The upstream gedit README is kept as
[README.upstream.md](README.upstream.md).

## Privacy

- No telemetry, no update checks, no crash upload, no analytics.
- The editor only accesses the network when **you** open a remote location
  (for example `sftp://…` on the command line or in the file chooser), or
  <kbd>Ctrl</kbd>+click a web link in the Markdown preview (handed to your
  default browser).
  Build with `-Dremote_uris=false` to refuse remote locations altogether; the
  Flatpak build has no network access.
- The Markdown preview never loads anything from the network: only local
  images are shown, found as Obsidian finds them (next to the note, in the
  vault's attachment folder from `.obsidian/app.json`, or by name anywhere
  in the vault); remote and missing images keep their Markdown source; HTML and CSS in a
  document can only format text (no `url()`, `@import` or scripts), and only
  `https:`, `http:`, `mailto:` and relative links can be opened. Fonts and
  the math renderer are bundled; nothing is downloaded.
- The recently-used list is **off** by default (Preferences → View →
  *Remember recently used files*). When on, only local files are added. Note:
  files you pick in the GTK file chooser can still be recorded by GTK itself
  according to your desktop's "file history" setting.
- State files (`~/.config/gedit-obsidianite/accels`,
  `~/.local/share/gedit-obsidianite/gedit-metadata.xml`, which stores cursor
  positions and encodings of opened files) are mode 0600 in 0700 directories.
  Temporary files for drag-and-drop go to `$XDG_RUNTIME_DIR`. Saving uses
  temporary files in the document's directory, never elsewhere.
- No document content is written to logs.

## Installing

The simplest way is the script in the source folder. It checks what your
system needs, offers to install missing packages (apt, dnf, pacman or
zypper; asks before using `sudo`), builds the pinned libraries once (about
5 minutes), builds and installs the editor for your user in `~/.local`:

```sh
./install.sh              # install, or upgrade an installed version
./install.sh status       # what is installed where
./install.sh uninstall    # remove exactly the installed files
./install.sh uninstall --purge   # … and the settings and user data
```

An upgrade keeps a backup of the installed version and puts it back if
anything fails; files the new version no longer has are removed. Your own
plugins, styles and document metadata are never touched. Options:
`--system` (all users, `/usr/local`, uses `sudo`), `--prefix DIR`,
`--offline` with `--downloads DIR` (pinned sources fetched earlier),
`--no-packages`, `--with-tests`, `--dry-run`, `--yes`; `./install.sh help`
lists them all. Every run is logged in `~/.cache/gedit-obsidianite/`.
Upgrading from 1.0.x (installed with `meson install`) works the same way.

The launcher icon follows your desktop: while the desktop is dark (dark
style, or a GTK theme whose name contains "dark") it shows the light logo,
otherwise the dark logo. The installer sets it, and the application corrects
it at startup and whenever you switch between dark and light mode.

## Building by hand

Tested on Ubuntu 22.04 / Zorin OS 17 (GCC 11, GLib 2.72, Meson 0.61 in the
distribution) and Ubuntu 24.04 (GCC 13, GLib 2.80). Everything the
distribution does not provide in a recent enough version is pinned in
[deps.lock](deps.lock) and built into a private prefix from sha256-verified
tarballs: the libgedit libraries, cmark-gfm, Meson 1.12.1 (always) and
GLib 2.80.0 (only when the system GLib is older than 2.78). The distribution's
`meson` package is not used, so its version does not matter.

1. System packages (Debian, Ubuntu, Zorin OS, Linux Mint):

   ```sh
   sudo apt install build-essential ninja-build cmake pkg-config gettext itstool curl patch xz-utils \
     python3 python3-packaging libgtk-3-dev libpeas-dev libgspell-1-dev libhandy-1-dev \
     libxml2-dev libxml2-utils libicu-dev gsettings-desktop-schemas-dev libfontconfig-dev \
     libffi-dev libpcre2-dev zlib1g-dev libmount-dev \
     desktop-file-utils appstream xvfb
   ```

   `ci/build-deps.sh` checks these first and prints the `apt install` line for
   anything missing. Homebrew is not needed, and neither the distribution's
   nor Homebrew's `meson` is used. If Homebrew is on your `PATH`, the build
   still uses the system compiler, linker, `pkg-config`, CMake and Python 3
   and ignores Homebrew's libraries (its linker would otherwise link
   libraries built for a newer glibc). CMake 3 and 4 both work.

2. Dependencies (about 5 minutes; fetches only from archive.ubuntu.com and
   files.pythonhosted.org):

   ```sh
   ci/build-deps.sh "$HOME/.local/obsidianite-deps"
   ```

   It writes `$HOME/.local/obsidianite-deps/obsidianite-env.sh` with the
   paths, the hardening flags your compiler supports (GCC 11 lacks
   `-ftrivial-auto-var-init` and gets `_FORTIFY_SOURCE=2`) and the extra
   Meson options for your system.

3. gedit-obsidianite, installed for your user in `~/.local` (no `sudo`):

   ```sh
   . "$HOME/.local/obsidianite-deps/obsidianite-env.sh"
   CFLAGS="$OBS_CFLAGS" LDFLAGS="$OBS_LDFLAGS" meson setup build --prefix="$HOME/.local" \
     --buildtype=release -Db_lto=true -Db_pie=true -Dgtk_doc=false $OBS_MESON_ARGS
   ninja -C build
   meson test -C build --no-suite gui                 # optional
   xvfb-run -a meson test -C build --suite gui         # optional
   meson install -C build
   ```

   Start it from the applications menu (log out and in once if
   `~/.local/bin` was not on your `PATH` yet) or with `gedit-obsidianite`.
   The installed program finds its private libraries by itself; the
   environment file is only needed for building. Remove it with
   `ninja -C build uninstall` (or `./install.sh uninstall`).

With a private GLib (older systems) the program still uses the system's GIO
modules, so settings are saved through dconf and remote locations open through
GVfs as usual; GObject introspection data for libgedit is not built there
(`-Dintrospection=false`, nothing in the application uses it).

CI and release builds add `-Dwerror=true -Dwarning_level=3` (`ci/run.sh`).

### Build options

| Option | Default | Effect |
|---|---|---|
| `markdown` | true | Markdown live preview |
| `obsidianite_theme` | true | Default value of the runtime theme setting |
| `large_doc_engine` | true | Large-file view |
| `remote_uris` | true | Allow opening remote (GVFS) locations |
| `python_loader` | false | Must stay false (gedit 51.1 has no Python loader) |
| `introspection` | true | GObject introspection data for libgedit (`false` with a private GLib) |
| `fuzzing` | auto | libFuzzer harnesses (clang) |

### Settings

Schema `org.example.GeditObsidianite.preferences.obsidianite`: `ui-theme`
(`system`/`obsidianite`), `recent-files-enabled`, `large-doc-threshold-bytes`,
`large-doc-threshold-lines`, `large-doc-max-size`, `markdown-preview-max-bytes`,
`markdown-source-mode`, `markdown-font-custom`, `markdown-font`,
`markdown-inline-title`, `markdown-images`, `native-style-scheme-light`,
`native-style-scheme-dark` (the native schemes remembered while Obsidianite
is selected).

## Testing and audits

- `ci/run.sh` runs lint, the network audit, build, tests, sanitizers,
  fuzzing, the egress and socket-trace tests, hardening checks, the SBOM and
  packaging.
- `tests/parity/run-parity.sh` compares the fork with an unmodified gedit 51.1
  build (open/save round trip, search/replace, undo, CLI, highlighting).
- `tests/corpus/gen.sh` generates the large-file corpus outside the tree;
  `tests/lazy/run-t-lazy.sh` checks the large-document core on it and
  `tests/perf/run-perf.sh` measures it; `tests/perf/check-thresholds.py`
  compares a run with the locked limits in `tests/thresholds.toml`.
- `tests/privacy/` (socket trace, no recently-used or stray files),
  `tests/security/t-sec-5.sh` (malicious inputs) and `tests/ux/` (AT-SPI)
  drive the installed application under Xvfb.
- `ci/clean-room.sh` rebuilds from an extracted release tarball and runs the
  upstream test suite.
- Results of the release candidate are in [audit/](audit/), decisions in
  [DECISIONS.md](DECISIONS.md).

## License

GPL-2.0-or-later, like gedit (see [COPYING](COPYING) and [AUTHORS](AUTHORS)).
The bundled fonts in `data/fonts/` (Rubik, KaTeX) are under the SIL Open
Font License 1.1 (`data/fonts/OFL-Rubik.txt`, `data/fonts/OFL-KaTeX.txt`).
The application logos (dark logo on light windows, light logo on dark
windows) are the project owner's. The callout icons are drawn from Lucide's path data (ISC license,
`data/licenses/LICENSE-Lucide.txt`).
"gedit" is the name of the upstream project; this fork is not affiliated with
it or with the GNOME Foundation.
