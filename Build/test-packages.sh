#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Install the packages of this run in out/ into a clean trixie arm64 build root,
# as on a phone: only their declared dependencies. Needs the device and veyrune*
# packages in out/.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
make_base
w=$PKG_BUILD/install
discard "$w"
mkdir -p "$w/build/repository" "$w/build/deb"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
cp "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb "$OUT"/veyrune-vetrio_*_all.deb \
  "$OUT"/veyrune_*_arm64.deb "$w/build/deb/"
in_overlay "$w" "bash /build/repository/Tests/Packages/install.sh"
discard "$w"
