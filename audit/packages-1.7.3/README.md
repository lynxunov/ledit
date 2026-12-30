# ledit 1.7.3 — package checks (2026-12-30)

- .deb and .rpm built twice: byte-identical.
  - 070fcbbdb88cdfd00a64b29915a771a9c4bd08ea5e6defdf1f9d8633f1916ca0  ledit_1.7.3-1_amd64.deb
  - 746864aa52e75c6fd6d491a6e5bf653df1f0da5786ca68905dc3414a3f54a45e  ledit-1.7.3-1.x86_64.rpm
- `gui-start`: 328 starts, 116 segmentation faults with the 1.7.2 font code, 0 with the fix.
- 1.7.2 with only `use-default-font=true` in the settings: segmentation fault; upgraded by install.sh to 1.7.3 with the same settings: starts.
