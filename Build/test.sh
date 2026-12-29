#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Run the repository's tests inside the trixie arm64 build root.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
make_base
w=$PKG_BUILD/test
discard "$w"
mkdir -p "$w/build/repository"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
in_overlay "$w" "apt-get -qq update
  apt-get -y --no-install-recommends install python3 python3-hypothesis git \
    clang-19 lld-19 cmake ninja-build pkgconf libglib2.0-dev libgtest-dev librapidcheck-dev >/dev/null
  cd /build/repository
  python3 -B -m unittest discover -v -s Tests
  sh Tests/test_boot_update.sh
  cmake -G Ninja -S . -B /build/cmake --toolchain /build/repository/Toolchain/Userspace.cmake
  cmake --build /build/cmake
  ctest --test-dir /build/cmake --output-on-failure --no-tests=error"
discard "$w"
