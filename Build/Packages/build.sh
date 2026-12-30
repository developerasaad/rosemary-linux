#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# build.sh [key]: build the project's Debian packages into out/, with their source
# revisions in out/packages.SOURCES. Packages whose inputs did not change are
# taken from .temporary/cache/packages. "key" only prints the cache key.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
# shellcheck source=Build/Packages/overlay.sh
. "$ROOT/Build/Packages/overlay.sh"
CACHE=$TMP/cache/packages
device=${DEVICE_DIR#"$ROOT"/}

# What the C++ packages are built from, besides their own packaging.
USERSPACE=(CMakeLists.txt Toolchain System Build/Dependencies/Skia
  Build/Dependencies/WlrProtocols LICENSE)
# name, the script that stages its source tree, and the paths it is built from.
PACKAGES=(
  "veyrune-device-$DEVICE_CODENAME device.sh Packaging/veyrune-device-$DEVICE_CODENAME $device/Configuration $device/Device.toml $KERNEL_SOURCE"
  "phoc phoc.sh Build/Dependencies/Phoc"
  "veyrune-vetrio vetrio.sh Packaging/veyrune-vetrio Resources/Vetrio.lock"
  "veyrune-shell userspace.sh Packaging/veyrune-shell ${USERSPACE[*]}"
  "veyrune-session userspace.sh Packaging/veyrune-session ${USERSPACE[*]}"
)
# Inputs of every package: the builder and the build root. The snapshot timestamp
# in Toolchain/Sysroots fixes all dependency versions.
COMMON=(Build/common.sh Build/fetch.sh Build/manifest.py Build/Packages Toolchain/Sysroots)

package_key() { # name paths...
  {
    echo "$(uname -m) $1"
    shift
    git -C "$ROOT" ls-files -s -- "$@" "${COMMON[@]}"
  } | sha256sum | cut -c1-24
}

keys=()
for entry in "${PACKAGES[@]}"; do
  read -r name _ paths <<<"$entry"
  read -ra inputs <<<"$paths"
  keys+=("$(package_key "$name" "${inputs[@]}")")
done
if [ "${1:-}" = key ]; then
  echo "packages=packages-arm64-$(printf '%s\n' "${keys[@]}" | sha256sum | cut -c1-24)"
  exit 0
fi

mkdir -p "$CACHE"
: > "$OUT/packages.SOURCES"
kept=" "
for i in "${!PACKAGES[@]}"; do
  read -r name stage _ <<<"${PACKAGES[$i]}"
  c=$CACHE/$name-${keys[$i]}
  if [ ! -f "$c/.complete" ]; then
    make_base
    w=$PKG_BUILD/$name
    discard "$w"
    mkdir -p "$w/build"
    "$ROOT/Build/Packages/$stage" "$w/build/source" "$name"
    echo "::group::build $name"
    in_overlay "$w" "apt-get -qq update
      cd /build/source
      apt-get -y --no-install-recommends build-dep ./
      dpkg-query -W -f '\${Package}=\${Version}\n' >/build/SYSROOT
      DEB_BUILD_OPTIONS='parallel=$(nproc) noautodbgsym' dpkg-buildpackage -b -uc -us"
    echo "::endgroup::"
    rm -rf -- "${c:?}"
    mkdir -p "$c"
    cp "$w"/build/*.deb "$w/build/SYSROOT" "$c/"
    echo "package $name built from repository commit $(git -C "$ROOT" rev-parse HEAD)," \
      "Debian snapshot $DEBIAN_SNAPSHOT, sysroot sha256:$(sha256sum < "$c/SYSROOT" | cut -d' ' -f1)" > "$c/SOURCES"
    touch "$c/.complete"
    discard "$w"
  else
    echo "== $name: cached"
  fi
  for deb in "$c"/*.deb; do
    "$ROOT/Build/Packages/check.sh" "$deb"
    rm -f -- "$OUT/$(dpkg-deb -f "$deb" Package)"_*.deb
    cp "$deb" "$OUT/"
  done
  cat "$c/SOURCES" >> "$OUT/packages.SOURCES"
  kept+="$c "
done
# Drop cache entries that no longer match any package.
for c in "$CACHE"/*; do
  [[ $kept == *" $c "* ]] || rm -rf -- "$c"
done
ls -l "$OUT"/*.deb
