#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Run the repository's tests inside the trixie arm64 build root, then the built
# system on a headless compositor, whose screens become the reference images.
# Needs the veyrune packages of this run in out/.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
device=$(ls "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb)
"$ROOT/Build/Dependencies/Skia/build.sh"
make_base
w=$PKG_BUILD/test
discard "$w"
mkdir -p "$w/build/repository" "$w/build/deb"
git -C "$ROOT" archive HEAD | tar -x -C "$w/build/repository"
cp -r "$TMP/cache/skia" "$w/build/skia"
# The icon tests use the icons of the package that build.sh made.
dpkg-deb -x "$OUT"/veyrune-vetrio_*_all.deb "$w/build/vetrio"
cp "$device" "$OUT"/veyrune-vetrio_*_all.deb "$OUT"/veyrune_*_arm64.deb "$w/build/deb/"
# The libraries, and what the service tests run their fakes with: polkitd only for
# its authentication helper. PAM is tested with a test user, and with a service
# that is broken on purpose. The device package replaces configuration that
# initramfs-tools generates.
status=0
in_overlay "$w" "apt-get -qq update
  apt-get -y --no-install-recommends -o Dpkg::Options::=--force-confnew install python3 python3-hypothesis git \
    clang-19 libclang-rt-19-dev lld-19 cmake ninja-build pkgconf libglib2.0-dev libgtest-dev librapidcheck-dev \
    libegl-dev libfontconfig-dev libfreetype-dev libgles-dev libharfbuzz-dev libicu-dev \
    libjpeg62-turbo-dev libpng-dev libwayland-dev libxkbcommon-dev wayland-protocols zlib1g-dev \
    libnm-dev libpolkit-agent-1-dev libpulse-dev librsvg2-dev libjson-glib-dev libpam0g-dev \
    libcrypt-dev libdrm-dev libpixman-1-dev libsystemd-dev libvterm-dev libwlroots-0.18-dev \
    libxcb-ewmh-dev libxcb-icccm4-dev \
    fonts-inter fonts-dejavu-core foot grim x11-apps xwayland dbus polkitd pulseaudio python3-dbusmock systemd greetd \
    /build/deb/*.deb >/dev/null
  export VEYRUNE_TEST_USER=veyrune-test VEYRUNE_TEST_PASSWORD=veyrunetest
  useradd --create-home \$VEYRUNE_TEST_USER
  echo \$VEYRUNE_TEST_USER:\$VEYRUNE_TEST_PASSWORD | chpasswd
  echo 'auth required pam_veyrune_missing.so' >/etc/pam.d/veyrune-broken
  cd /build/repository
  python3 -B -m unittest discover -v -s Tests
  sh Tests/test_boot_update.sh
  cmake -G Ninja -S . -B /build/cmake --toolchain /build/repository/Toolchain/Userspace.cmake \
    -DVEYRUNE_SKIA_DIR=/build/skia -DVEYRUNE_GALLERY_DIR=/build/reference \
    -DVEYRUNE_VETRIO_DIR=/build/vetrio/usr/share/veyrune-vetrio
  cmake --build /build/cmake
  ctest --test-dir /build/cmake --output-on-failure --no-tests=error
  # Again with AddressSanitizer and UBSan, and the threaded parts with TSan. Leaks
  # are not reported: GLib and fontconfig keep allocations for the process.
  cmake -G Ninja -S . -B /build/asan --toolchain /build/repository/Toolchain/Userspace.cmake \
    -DVEYRUNE_SKIA_DIR=/build/skia -DVEYRUNE_SANITIZE=address,undefined \
    -DVEYRUNE_VETRIO_DIR=/build/vetrio/usr/share/veyrune-vetrio
  cmake --build /build/asan
  ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1 \
    ctest --test-dir /build/asan --output-on-failure --no-tests=error -E '^pam$'
  cmake -G Ninja -S . -B /build/tsan --toolchain /build/repository/Toolchain/Userspace.cmake \
    -DVEYRUNE_SKIA_DIR=/build/skia -DVEYRUNE_SANITIZE=thread \
    -DVEYRUNE_VETRIO_DIR=/build/vetrio/usr/share/veyrune-vetrio
  cmake --build /build/tsan --target foundation_tests authentication_tests
  ctest --test-dir /build/tsan --output-on-failure --no-tests=error -R '^(Greetd|LockMachine|MainLoop)'
  bash Tests/System/screens.sh /build/reference" || status=$?
# Reference images of the interface, for review.
rm -rf -- "${OUT:?}/reference"
mkdir -p "$OUT/reference"
# Kept after a failure too, to see what went wrong.
cp "$w/build/reference/"* "$OUT/reference/" 2>/dev/null || true
discard "$w"
exit "$status"
