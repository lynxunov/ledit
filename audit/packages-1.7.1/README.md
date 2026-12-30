# ledit 1.7.1 — package checks (2026-12-30)

- `ci/package-binary.sh` with the Ubuntu 22.04 sysroot of 1.7.0 and the
  pinned libraries of 1.7.0 (deps.lock and patches unchanged), built twice:
  byte-identical.
  - deb 58aed2550a8e39b786b7621526e308d6ec33b8253e0a96982215dd77c6d86068
  - rpm 0872f42b1b8e999e1fcb0b992429b93948cee1544b7a99a33e81c75ffee1328f
- lintian: only `initial-upload-closes-no-bugs` (as before).
- `.deb` installed with apt on Ubuntu 24.04 (host): a 520 KB one-line JSON
  opens in the viewer with "Very long lines (520.6 kB, the longest 520 560
  bytes; 1 line, UTF-8)" and the buttons Open Formatted Copy and Open
  Editable Copy; the same with Ubuntu 22.04's libraries through its own
  loader (libsecret, libgcrypt, GTK, GLib from the 22.04 tree). The
  formatted copy itself is exercised by `gui-long-lines` (build tree).
- Catalogs in the package: "%s line" plural forms and the new texts present
  in de, fr, ru, pl, ja (checked with Python's gettext on the `.mo` files).
- `.rpm` installed into a scratch root (`rpm --root … --nodeps
  --noscripts`): same file list as the `.deb` (documentation and license
  folders aside), 37 font files.
- `install.sh upgrade --dry-run` with a deps prefix stamped by 1.7.0:
  rebuilds the pinned libraries once; with libsecret and libgcrypt hidden
  from pkg-config: reports `libsecret-1 >= 0.20` missing and installs the
  apt list with libsecret-1-dev and libgcrypt20-dev.
- Not done: running the `.rpm` on Fedora or openSUSE (mirrors not reachable
  from the build machine).
