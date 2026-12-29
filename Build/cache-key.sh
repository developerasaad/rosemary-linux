#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Print the kernel and toolchain cache keys as NAME=KEY lines. A key covers the
# architecture, the host package versions and the content of every tracked input,
# which includes the source revision, patches, configuration and build scripts.
# Run host-packages.sh first.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
host=$TMP/host-packages
[ -f "$host" ] || { echo "run Build/host-packages.sh kernel first" >&2; exit 1; }
device=${DEVICE_DIR#"$ROOT"/}
key() {
  { uname -m; cat "$host"; git -C "$ROOT" ls-files -s -- "$@"; } | sha256sum | cut -c1-24
}
toolchain=$(key Toolchain/Kernel.lock Build/fetch.sh)
kernel=$(key "$KERNEL_SOURCE" Toolchain/Kernel.lock "$device/$KERNEL_FRAGMENT" "$device/Device.toml" \
  "$device/Boot/Testboot/reboot-mode.c" Build/common.sh Build/fetch.sh Build/kernel.sh Build/manifest.py)
echo "toolchain=toolchain-arm64-$toolchain"
echo "kernel=kernel-arm64-$kernel"
