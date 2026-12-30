#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Install the packages of this run in out/ into a clean trixie arm64 build root,
# as on a phone: only their declared dependencies, with another display manager
# in place. Needs the device, phoc and veyrune-* packages in out/.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
# shellcheck source=Build/Dependencies/Phoc/Source.lock
. "$ROOT/Build/Dependencies/Phoc/Source.lock"
make_base
w=$PKG_BUILD/install
discard "$w"
mkdir -p "$w/build/repository" "$w/build/deb"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
cp "$OUT/phoc_${PHOC_LOCAL_VERSION}_arm64.deb" "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb \
  "$OUT"/veyrune-vetrio_*_all.deb "$OUT"/veyrune-shell_*_arm64.deb \
  "$OUT"/veyrune-session_*_arm64.deb "$w/build/deb/"
in_overlay "$w" "bash /build/repository/Tests/Packages/install.sh"
discard "$w"
