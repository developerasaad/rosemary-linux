#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# userspace.sh SOURCE_DIR NAME: stage the source tree of veyrune-shell or
# veyrune-session: the C++ sources, Packaging/NAME, Skia and the protocols.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
S=${1:?source directory} NAME=${2:?package name}
# shellcheck source=Build/Dependencies/Skia/Source.lock
. "$ROOT/Build/Dependencies/Skia/Source.lock"
mkdir -p "$S"
git -C "$ROOT" archive HEAD CMakeLists.txt Toolchain System Build/Dependencies/Skia/Skia.cmake |
  tar -x -C "$S"
cp -a "$ROOT/Packaging/$NAME/debian" "$S/debian"
"$ROOT/Build/Dependencies/Skia/build.sh"
cp -r "$TMP/cache/skia" "$S/skia"
"$ROOT/Build/Dependencies/WlrProtocols/fetch.sh" "$S/wlr-protocols"
# The notices of what the binary holds: Veyrune, the static Skia, the protocols
# and the code adapted from cutefish-toolkit.
{
  echo "$NAME, built from https://github.com/developerasaad/rosemary-linux"
  echo
  cat "$ROOT/LICENSE"
  echo
  echo "System/Graphics/EglRenderer.cpp adapts code of cutefish-toolkit,"
  echo "Copyright (c) 2026 Reion Wong, under the same BSD-3-Clause terms."
  echo
  echo "Skia $SKIA_COMMIT is linked statically:"
  echo
  cat "$S/skia/LICENSE"
  echo
  echo "Protocol code generated from wlr-protocols:"
  for xml in layer-shell output-power-management foreign-toplevel-management; do
    sed -n '/<copyright>/,/<\/copyright>/{/copyright>/!p;}' "$S/wlr-protocols/unstable/wlr-$xml-unstable-v1.xml"
  done
} >"$S/debian/copyright"
cat >"$S/debian/changelog" <<EOF
$NAME (1.0+$VERSION_STAMP) $DEBIAN_SUITE; urgency=medium

  * Built from this repository.

 -- Veyrune <root@localhost>  $(date -u -R -d "@$VERSION_STAMP")
EOF
