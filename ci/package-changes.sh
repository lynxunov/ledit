#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Changed/new-files delivery (plan §8.3): a .tar.xz holding only the files of
# the release tree that are new or differ from upstream gedit 51.1, plus
# CHANGES-MANIFEST.txt (A = added, M = modified, D = removed or renamed away).
# usage: ci/package-changes.sh RELEASE_TARBALL UPSTREAM_SRC_DIR OUTDIR
set -euo pipefail
T=$1; U=$(cd "$2" && pwd); OUT=$(mkdir -p "$3" && cd "$3" && pwd)
REL=gedit-obsidianite-1.3.2
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
tar -C "$W" -xJf "$T"
R=$W/$REL
mkdir -p "$W/changes/$REL"
M=$W/changes/$REL/CHANGES-MANIFEST.txt
{ echo "# gedit-obsidianite 1.3.2 vs gedit 51.1 (tag tarball). A added, M modified, D removed/renamed away."
  (cd "$R" && find . -type f | sed 's|^\./||' | LC_ALL=C sort) | while read -r f; do
    if [ ! -f "$U/$f" ]; then echo "A $f"; elif ! cmp -s "$R/$f" "$U/$f"; then echo "M $f"; fi
  done
  (cd "$U" && find . -type f | sed 's|^\./||' | LC_ALL=C sort) | while read -r f; do
    [ -f "$R/$f" ] || echo "D $f"
  done; } > "$M"
grep -E '^[AM] ' "$M" | cut -c3- | while read -r f; do
  mkdir -p "$W/changes/$REL/$(dirname "$f")"; cp -p "$R/$f" "$W/changes/$REL/$f"
done
E=$(cat "$R/SOURCE_DATE_EPOCH")
tar --sort=name --mtime="@$E" --owner=0 --group=0 --numeric-owner --format=gnu \
    -C "$W/changes" -cf - $REL | XZ_OPT=-9e xz -T1 > "$OUT/${REL}-changes.tar.xz"
cp "$M" "$OUT/CHANGES-MANIFEST.txt"
(cd "$OUT" && sha256sum ${REL}-changes.tar.xz > ${REL}-changes.tar.xz.sha256)
echo "$OUT/${REL}-changes.tar.xz $(grep -c '^A ' "$M") added, $(grep -c '^M ' "$M") modified, $(grep -c '^D ' "$M") removed"
