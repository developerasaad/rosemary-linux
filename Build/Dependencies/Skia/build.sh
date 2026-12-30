#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
# SPDX-License-Identifier: BSD-3-Clause
#
# build.sh [key]: build the pinned Skia statically in the Debian build root into
# .temporary/cache/skia: lib/*.a, the headers below include/, modules/ and src/,
# and Skia's LICENSE. A cached build of the same inputs is kept. "key" only prints the cache
# key. Fetching follows cutefish-toolkit's scripts/fetch-skia.sh.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../../common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
here=Build/Dependencies/Skia
# shellcheck source=Build/Dependencies/Skia/Source.lock
. "$ROOT/$here/Source.lock"
# The source revision, build flags, toolchain and sysroot. The snapshot timestamp
# in Toolchain/Sysroots fixes the compiler and every library version.
hash=$({
  uname -m
  git -C "$ROOT" ls-files -s -- "$here/Source.lock" "$here/args.gn" "$here/build.sh" \
    Toolchain/Sysroots Build/Packages/overlay.sh
} | sha256sum | cut -c1-24)
if [ "${1:-}" = key ]; then
  echo "skia=skia-arm64-$hash"
  exit 0
fi
dist=$TMP/cache/skia
if [ "$(cat "$dist/.key" 2>/dev/null)" = "$hash" ]; then
  echo "== Skia: cached"
  cat "$dist/SOURCES"
  exit 0
fi
src=$TMP/src/skia
if [ ! -d "$src/.git" ]; then
  git init -q "$src"
  git -C "$src" remote add origin "$SKIA_URL"
fi
git -C "$src" sparse-checkout set --cone build_overrides experimental/ffmpeg gn include modules \
  src third_party
git -C "$src" fetch -q --filter=blob:none --depth 1 origin "$SKIA_COMMIT"
git -C "$src" checkout -q --detach "$SKIA_COMMIT"
make_base
w=$TMP/build/skia
discard "$w"
mkdir -p "$w/build/skia"
tar -C "$src" --exclude=./.git -cf - . | tar -C "$w/build/skia" -xf -
cp "$ROOT/$here/args.gn" "$w/build/args.gn"
in_overlay "$w" "apt-get -qq update
  apt-get -y --no-install-recommends install clang-19 generate-ninja ninja-build python3 pkgconf \
    libegl-dev libgles-dev libfontconfig-dev libfreetype-dev libharfbuzz-dev libicu-dev \
    libjpeg62-turbo-dev libpng-dev zlib1g-dev >/dev/null
  dpkg-query -W -f '\${Package}=\${Version}\n' >/build/SYSROOT
  cd /build/skia
  mkdir -p out/static
  cp /build/args.gn out/static/
  gn gen out/static
  ninja -C out/static skia modules/skparagraph modules/skshaper modules/skunicode
  mkdir -p /build/dist/lib
  cp out/static/*.a /build/dist/lib/
  find include modules src -name '*.h' -exec cp --parents -t /build/dist {} +"
rm -rf -- "${dist:?}"
mkdir -p "$dist"
cp -r "$w/build/dist/." "$w/build/SYSROOT" "$src/LICENSE" "$dist/"
echo "Skia $SKIA_COMMIT ($SKIA_BRANCH), Debian snapshot $DEBIAN_SNAPSHOT," \
  "sysroot sha256:$(sha256sum < "$dist/SYSROOT" | cut -d' ' -f1)" > "$dist/SOURCES"
echo "$hash" > "$dist/.key"
discard "$w"
du -sh "$dist"
ls -l "$dist/lib"
