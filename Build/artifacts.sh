#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Collect the publishable set of a run from out/, each directory with checksums,
# a package manifest and the source revisions:
#   out/release/packages/  kernel, phoc and veyrune-* packages, kernel config, DTB
#   out/release/image/     boot, test boot and userdata images and Firmware.list
# Both hold device.env, the resolved device profile that the Installer reads.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
R=$OUT/release
rm -rf -- "${R:?}"
mkdir -p "$R/packages" "$R/image"
cp "$OUT"/linux-image-*_arm64.deb "$OUT"/phoc_*_arm64.deb "$OUT"/veyrune-*.deb "$OUT/kernel.config" "$OUT/${KERNEL_DTB##*/}" "$R/packages/"
cp "$OUT/boot.img" "$OUT/testboot.img" "$OUT/userdata.img" "$DEVICE_DIR/$SYSTEM_FIRMWARE" "$R/image/"
for d in "$R/packages" "$R/image"; do
  python3 -B "$ROOT/Build/manifest.py" "$DEVICE_DIR/Device.toml" > "$d/device.env"
done
for deb in "$R"/packages/*.deb; do
  printf '%s\t%s\t%s\t%s\n' "$(dpkg-deb -f "$deb" Package)" "$(dpkg-deb -f "$deb" Version)" \
    "$(dpkg-deb -f "$deb" Architecture)" "${deb##*/}"
done > "$R/packages/packages.manifest"
cp "$OUT/rootfs-core.packages" "$R/image/rootfs-core.manifest"
for d in "$R/packages" "$R/image"; do
  {
    echo "repository commit $(git -C "$ROOT" rev-parse HEAD)"
    cat "$OUT/kernel.SOURCES" "$OUT/packages.SOURCES"
  } > "$d/SOURCES"
done
echo "root file system assembled from $DEBIAN_MIRROR $DEBIAN_SUITE on $(date -u +%F)" >> "$R/image/SOURCES"
python3 -B "$ROOT/Build/checks.py" artifacts "$R"
for d in "$R/packages" "$R/image"; do
  (cd "$d" && sha256sum -- * > ../SHA256SUMS && mv ../SHA256SUMS .)
  cat "$d/SHA256SUMS"
done
cat "$R/packages/packages.manifest" "$R/packages/SOURCES"
