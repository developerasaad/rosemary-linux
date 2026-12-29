#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# host-packages.sh lint|kernel|image: install what a job needs on the CI host and
# record the versions, which are part of the cache keys.
set -euo pipefail
case ${1:?lint|kernel|image} in
  lint) packages=(shellcheck clang-format-19) ;;
  kernel) packages=(bc bison flex libssl-dev libelf-dev libdw-dev debhelper kmod cpio rsync device-tree-compiler) ;;
  image) packages=(mmdebstrap debian-archive-keyring zstd mkbootimg android-sdk-libsparse-utils cpio kmod) ;;
  *) echo "unknown package set $1" >&2; exit 1 ;;
esac
cd "$(dirname "$0")/.."
sudo apt-get update -q
sudo apt-get install -y -q "${packages[@]}"
mkdir -p .temporary
dpkg-query -W -f '${Package}=${Version}\n' "${packages[@]}" libc6-dev dpkg-dev > .temporary/host-packages
cat .temporary/host-packages
