# ledit 1.7.0 — package checks (2026-12-30)

- Ubuntu 22.04 sysroot rebuilt with libsecret-1-dev, libgcrypt20-dev and
  libgpg-error-dev (`ci/jammy-sysroot.sh`, 472 packages).
- `ci/package-binary.sh`: built from scratch once, then twice reusing the
  built dependencies after a packaging-only change; the two final builds
  are byte-identical (and the from-scratch build matched its reuse build).
  - deb ae8be4224e61241f7ad398908ab0ce34ce5fe16e5fccce229ada898f36a868a3
  - rpm 1d4d13c6a5de1cdd19fae3350beb99f29149cf46267881d07f8947d7886ae3a1
- New Depends: libsecret-1-0 (>= 0.20), libgcrypt20 (>= 1.9); Recommends:
  gnome-keyring | org.freedesktop.secrets. The rpm requires
  libsecret-1.so.0 and libgcrypt.so.20 (automatic).
- lintian: only `initial-upload-closes-no-bugs` (as before; overrides for
  the new fonts were not needed and were removed).
- `.deb` installed with apt on Ubuntu 24.04 (host): a Markdown note with a
  table in a callout and in a list item, Lexend text with Cyrillic, inline
  code in JetBrains Mono; run against Ubuntu 22.04's libraries through its
  own loader: same picture, libsecret and libgcrypt from the 22.04 tree.
- Session with the installed package (D-Bus session, gnome-keyring): two
  files opened, Quit through `app.quit` ended at once, `~/.local/state/ledit`
  0700 with `session.ini` 0600; the next start restored both tabs.
- `.rpm` installed into a scratch root (`rpm --root … --nodeps
  --noscripts`): same file list as the `.deb` (documentation folders aside),
  37 font files.
- Not done: running the `.rpm` on Fedora or openSUSE (mirrors not reachable
  from the build machine).
- Source tarball built twice: byte-identical; clean-room build of the
  tarball (warnings as errors) + tests 13 + 7 OK.
