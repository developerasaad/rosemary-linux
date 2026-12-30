#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# fetch.sh DIR: copy the pinned wlr-protocols XML files into DIR/unstable.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../../common.sh"
# shellcheck source=Build/Dependencies/WlrProtocols/Source.lock
. "$ROOT/Build/Dependencies/WlrProtocols/Source.lock"
destination=${1:?directory}
src=$TMP/src/wlr-protocols
if [ ! -d "$src/.git" ]; then
  git init -q "$src"
  git -C "$src" remote add origin "$WLR_PROTOCOLS_URL"
fi
git -C "$src" fetch -q --depth 1 origin "$WLR_PROTOCOLS_COMMIT"
git -C "$src" checkout -q --detach "$WLR_PROTOCOLS_COMMIT"
mkdir -p "$destination/unstable"
cp "$src"/unstable/*.xml "$destination/unstable/"
