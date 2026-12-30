# ledit 1.7.2 — package checks (2026-12-30)

- .deb and .rpm built twice: byte-identical.
  - 72917792ae52db7b6e3db10e837f295670d6e5c25349cb4fb642b088b2106b00  ledit_1.7.2-1_amd64.deb
  - 42f6a8152b7871ffcd92c27262236c33521c9141c59886ea86a59cff620a1568  ledit-1.7.2-1.x86_64.rpm
- install.sh run for real (not a dry run) with a private GLib: fresh
  installation, upgrade over existing libraries with an old stamp (rebuild),
  upgrade with current libraries: all successful, no download.
- The owner's apt conflict reproduced in an apt simulation; see D-BUILD-14.
- Application code unchanged since 1.7.1; also builds with GCC 11.
