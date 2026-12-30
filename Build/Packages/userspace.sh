#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# userspace.sh SOURCE_DIR NAME: stage the source tree of the veyrune package: the
# C++ sources, its packaging and integration files, and Skia.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
S=${1:?source directory} NAME=${2:?package name}
# shellcheck source=Build/Dependencies/Skia/Source.lock
. "$ROOT/Build/Dependencies/Skia/Source.lock"
mkdir -p "$S"
git -C "$ROOT" archive HEAD CMakeLists.txt Toolchain System Applications Build/Dependencies/Skia/Skia.cmake |
  tar -x -C "$S"
cp -a "$SYSTEM_PACKAGING/debian" "$S/debian"
cp -a "$SYSTEM_PACKAGING/files" "$S/files"
"$ROOT/Build/Dependencies/Skia/build.sh"
cp -r "$TMP/cache/skia" "$S/skia"
# The notices of what the binary holds: Veyrune and the static Skia.
{
  echo "$NAME, built from https://github.com/developerasaad/rosemary-linux"
  echo
  cat "$ROOT/LICENSE"
  echo
  echo "System/Graphics/Compositor/LayerRenderer.cpp adapts code of cutefish-toolkit,"
  echo "Copyright (c) 2026 Reion Wong, under the same BSD-3-Clause terms."
  echo
  echo "Skia $SKIA_COMMIT is linked statically:"
  echo
  cat "$S/skia/LICENSE"
} >"$S/debian/copyright"
cat >"$S/debian/changelog" <<EOF
$NAME (1.0+$VERSION_STAMP) $DEBIAN_SUITE; urgency=medium

  * Built from this repository.

 -- Veyrune <root@localhost>  $(date -u -R -d "@$VERSION_STAMP")
EOF
