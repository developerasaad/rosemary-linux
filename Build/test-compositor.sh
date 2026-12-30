#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Session lock tests of the patched phoc of this run, headless, inside the trixie
# arm64 build root. Needs the phoc and device packages in out/.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
# shellcheck source=Build/Dependencies/Phoc/Source.lock
. "$ROOT/Build/Dependencies/Phoc/Source.lock"
phoc=$(ls "$OUT/phoc_${PHOC_LOCAL_VERSION}_arm64.deb")
device=$(ls "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb)
make_base
w=$PKG_BUILD/compositor
discard "$w"
mkdir -p "$w/build/repository" "$w/build/deb"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
cp "$phoc" "$w/build/deb/phoc.deb"
dpkg-deb -x "$device" "$w/build/device"
in_overlay "$w" "bash /build/repository/Tests/Compositor/run.sh" \
  "$DEBIAN_SNAPSHOT $DEBIAN_SUITE $PHOC_LOCAL_VERSION"
discard "$w"
