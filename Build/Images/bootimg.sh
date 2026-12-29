#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# bootimg.sh RAMDISK OUTPUT: header v2 image with the address layout of the stock boot_a.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
DTB=${DTB:-$OUT/${KERNEL_DTB##*/}}
# LK merges the dtbo partition into this DTB and refuses to boot if that fails,
# so check the merge here. .temporary/diag/dtbo0.dtbo is entry 0 of the dtbo partition.
DTBO=$TMP/diag/dtbo0.dtbo
[ -f "$DTBO" ] && fdtoverlay -i "$DTB" -o "$TMP/tmp/merged.dtb" "$DTBO"
# LK builds the command line, so CONFIG_CMDLINE is ignored; options go in the header.
CMDLINE="$(cat "$DEVICE_DIR/Configuration/etc/rosemary/cmdline") ${EXTRA_CMDLINE:-}"
"$DEVICE_DIR/Configuration/usr/sbin/rosemary-mkbootimg" "$OUT/Image.gz" "$DTB" "$1" "$CMDLINE" "$2"
