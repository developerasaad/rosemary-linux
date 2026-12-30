#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Run the repository's tests inside the trixie arm64 build root. The session
# tests run on the phoc, device, shell and session packages of this run in out/.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
# shellcheck source=Build/Dependencies/Phoc/Source.lock
. "$ROOT/Build/Dependencies/Phoc/Source.lock"

phoc=$(ls "$OUT/phoc_${PHOC_LOCAL_VERSION}_arm64.deb")
device=$(ls "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb)
"$ROOT/Build/Dependencies/Skia/build.sh"
make_base
w=$PKG_BUILD/test
discard "$w"
mkdir -p "$w/build/repository"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
cp -r "$TMP/cache/skia" "$w/build/skia"
"$ROOT/Build/Dependencies/WlrProtocols/fetch.sh" "$w/build/wlr-protocols"
# The icon tests use the icons of the package that build.sh made.
dpkg-deb -x "$OUT"/veyrune-vetrio_*_all.deb "$w/build/vetrio"
mkdir -p "$w/build/deb"
cp "$phoc" "$device" "$OUT"/veyrune-vetrio_*_all.deb "$OUT"/veyrune-shell_*_arm64.deb \
  "$OUT"/veyrune-session_*_arm64.deb "$w/build/deb/"
dpkg-deb -x "$device" "$w/build/device"
# The libraries, what the smoke tests need to run a compositor, and what the
# service tests run their fakes with: polkitd only for its authentication helper.
# The input method protocol of the interface's test client comes from the wlroots
# source. The last command shows what the smoke tests rendered with, which ctest
# hides.
#
# The session and the shell are their packages, with a test user whose password PAM
# checks, and a PAM service that is broken on purpose. The device package replaces
# configuration that initramfs-tools generates.
in_overlay "$w" "echo 'deb-src $SNAPSHOT/debian/$DEBIAN_SNAPSHOT $DEBIAN_SUITE main' \
    >/etc/apt/sources.list.d/sources.list
  apt-get -qq update
  apt-get -y --no-install-recommends -o Dpkg::Options::=--force-confnew install python3 python3-hypothesis git \
    clang-19 lld-19 cmake ninja-build pkgconf libglib2.0-dev libgtest-dev librapidcheck-dev \
    libegl-dev libfontconfig-dev libfreetype-dev libgles-dev libharfbuzz-dev libicu-dev \
    libjpeg62-turbo-dev libpng-dev libwayland-dev libxkbcommon-dev wayland-protocols zlib1g-dev \
    libnm-dev libpolkit-agent-1-dev libpulse-dev librsvg2-dev libjson-glib-dev libpam0g-dev \
    fonts-inter grim libegl-mesa0 libgl1-mesa-dri sway wtype \
    polkitd pulseaudio python3-dbusmock systemd greetd /build/deb/*.deb >/dev/null
  export VEYRUNE_TEST_USER=veyrune-test VEYRUNE_TEST_PASSWORD=veyrunetest
  useradd --create-home \$VEYRUNE_TEST_USER
  echo \$VEYRUNE_TEST_USER:\$VEYRUNE_TEST_PASSWORD | chpasswd
  echo 'auth required pam_veyrune_missing.so' >/etc/pam.d/veyrune-broken
  mkdir -p /build/sources
  cd /build/sources
  apt-get -qq source --only-source wlroots >/dev/null
  cd /build/repository
  python3 -B -m unittest discover -v -s Tests
  sh Tests/test_boot_update.sh
  sh Tests/test_session_select.sh
  cmake -G Ninja -S . -B /build/cmake --toolchain /build/repository/Toolchain/Userspace.cmake \
    -DVEYRUNE_SKIA_DIR=/build/skia -DVEYRUNE_WLR_PROTOCOLS_DIR=/build/wlr-protocols \
    -DVEYRUNE_INPUT_METHOD_XML=\$(echo /build/sources/wlroots-*/protocol/input-method-unstable-v2.xml) \
    -DVEYRUNE_GALLERY_DIR=/build/reference -DVEYRUNE_VETRIO_DIR=/build/vetrio/usr/share/veyrune-vetrio
  cmake --build /build/cmake
  ctest --test-dir /build/cmake --output-on-failure --no-tests=error
  # Both run, so that a failure of the first does not hide the second.
  compositor=0
  bash Tests/Session/compositor.sh /build/cmake/Tests/session_compositor_tests \
    /build/device/etc/veyrune/phoc.ini || compositor=1
  bash Tests/Session/compositor.sh /build/cmake/Tests/shell_compositor_tests \
    /build/device/etc/veyrune/phoc.ini || compositor=1
  grep -E '^== |rendering |repainted |frames in |\[ +(OK|FAILED|SKIPPED) +\] (Graphics|InterfaceSmoke)' \
    /build/cmake/Testing/Temporary/LastTest.log
  exit \$compositor"
# Reference images of the interface, for review.
rm -rf -- "${OUT:?}/reference"
mkdir -p "$OUT/reference"
cp "$w/build/reference/"*.png "$OUT/reference/"
discard "$w"
