#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# run.sh SNAPSHOT SUITE VERSION: inside the build root of
# Build/test-compositor.sh, with the repository in /build/repository, the patched
# phoc in /build/deb and the device package unpacked in /build/device.
set -euo pipefail
snapshot=${1:?snapshot} suite=${2:?suite} version=${3:?phoc version}

# The test client uses protocol files of the phoc and wlroots sources.
echo "deb-src http://snapshot.debian.org/archive/debian/$snapshot $suite main" \
  >/etc/apt/sources.list.d/sources.list
apt-get -qq update
apt-get -y --no-install-recommends install /build/deb/phoc.deb xwayland libglib2.0-bin \
  clang-19 lld-19 cmake ninja-build pkgconf libwayland-dev wayland-protocols libxkbcommon-dev \
  libxcb1-dev libgtest-dev >/dev/null
mkdir -p /build/sources
cd /build/sources
apt-get -qq source --only-source "phoc=${version%+*}" wlroots >/dev/null

# The package pins its version and ships the window management defaults.
apt-cache policy phoc | tee /build/policy
grep -qF "*** $version 1001" /build/policy
[ "$(GSETTINGS_BACKEND=memory gsettings get sm.puri.phoc auto-maximize)" = true ]
[ "$(GSETTINGS_BACKEND=memory gsettings get sm.puri.phoc scale-to-fit)" = false ]

protocols=$(pkg-config --variable=pkgdatadir wayland-protocols)
phoc=(/build/sources/phoc-*/protocols)
wlroots=(/build/sources/wlroots-*/protocol)
files=(
  "$protocols/stable/xdg-shell/xdg-shell.xml"
  "$protocols/staging/ext-session-lock/ext-session-lock-v1.xml"
  "$protocols/unstable/text-input/text-input-unstable-v3.xml"
  "${phoc[0]}/phosh-private.xml"
  "${phoc[0]}/wlr-foreign-toplevel-management-unstable-v1.xml"
  "${phoc[0]}/wlr-layer-shell-unstable-v1.xml"
  "${phoc[0]}/wlr-output-power-management-unstable-v1.xml"
  "${phoc[0]}/wlr-screencopy-unstable-v1.xml"
  "${wlroots[0]}/input-method-unstable-v2.xml"
  "${wlroots[0]}/virtual-keyboard-unstable-v1.xml"
  "${wlroots[0]}/wlr-virtual-pointer-unstable-v1.xml"
)
cmake -G Ninja -S /build/repository/Tests/Compositor -B /build/cmake \
  --toolchain /build/repository/Toolchain/Userspace.cmake -DCMAKE_C_COMPILER=clang-19 \
  "-DPROTOCOL_FILES=$(IFS=';' && echo "${files[*]}")"
cmake --build /build/cmake

# The device's phoc.ini on a headless output of the device's panel size.
sed 's/^\[output:.*\]$/[output:HEADLESS-1]\nmode = 1080x2400/' /build/device/etc/veyrune/phoc.ini \
  >/build/phoc.ini
cat /build/phoc.ini
mkdir -m 700 /build/run
cd /build
# phoc's exit status does not show a crash of its session, hence the marker file.
status=0
XDG_RUNTIME_DIR=/build/run GSETTINGS_BACKEND=memory WLR_BACKENDS=headless WLR_RENDERER=pixman \
  G_MESSAGES_DEBUG=phoc-session-lock timeout 600 phoc -C /build/phoc.ini \
  -E "/bin/sh -c '/build/cmake/compositor_lock_test && touch /build/passed'" || status=$?
echo "phoc exited with status $status"
[ "$status" -eq 0 ] && [ -e /build/passed ]
