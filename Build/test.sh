#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Run the repository's tests inside the trixie arm64 build root.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
"$ROOT/Build/Dependencies/Skia/build.sh"
make_base
w=$PKG_BUILD/test
discard "$w"
mkdir -p "$w/build/repository"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
cp -r "$TMP/cache/skia" "$w/build/skia"
"$ROOT/Build/Dependencies/WlrProtocols/fetch.sh" "$w/build/wlr-protocols"
# The libraries, what the smoke test needs to run a compositor, and what the
# service tests run their fakes with: polkitd only for its authentication helper.
# The last command shows what the smoke test rendered with, which ctest hides.
in_overlay "$w" "apt-get -qq update
  apt-get -y --no-install-recommends install python3 python3-hypothesis git \
    clang-19 lld-19 cmake ninja-build pkgconf libglib2.0-dev libgtest-dev librapidcheck-dev \
    libegl-dev libfontconfig-dev libfreetype-dev libgles-dev libharfbuzz-dev libicu-dev \
    libjpeg62-turbo-dev libpng-dev libwayland-dev libxkbcommon-dev wayland-protocols zlib1g-dev \
    libnm-dev libpolkit-agent-1-dev libpulse-dev \
    fonts-inter grim libegl-mesa0 libgl1-mesa-dri sway wtype \
    polkitd pulseaudio python3-dbusmock >/dev/null
  cd /build/repository
  python3 -B -m unittest discover -v -s Tests
  sh Tests/test_boot_update.sh
  cmake -G Ninja -S . -B /build/cmake --toolchain /build/repository/Toolchain/Userspace.cmake \
    -DVEYRUNE_SKIA_DIR=/build/skia -DVEYRUNE_WLR_PROTOCOLS_DIR=/build/wlr-protocols
  cmake --build /build/cmake
  ctest --test-dir /build/cmake --output-on-failure --no-tests=error
  grep -E '^== |rendering |repainted |frames in |\[ +(OK|FAILED|SKIPPED) +\] Graphics' \
    /build/cmake/Testing/Temporary/LastTest.log"
discard "$w"
