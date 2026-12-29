#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# image.sh: out/userdata.img, an Android sparse ext4 image of
# out/rootfs-core.tar.zst. It holds no firmware, key or account: the Installer
# copies those to the phone. The file system grows to the partition on first boot.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
RAW=$TMP/build/userdata.raw
S=$(sudo mktemp -d -p "$TMP/build" stage.XXXXXX)
trap 'sudo rm -rf --one-file-system -- "$S"; sudo rm -f -- "$RAW"' EXIT
sudo chmod 755 "$S"
zstd -q -dc "$OUT/rootfs-core.tar.zst" | sudo tar -x --numeric-owner --xattrs --xattrs-include='*' -C "$S"
# Room for the content plus a third, at least 2 GiB.
size=$(($(sudo du -sm "$S" | cut -f1) * 4 / 3 + 1))
[ "$size" -ge 2048 ] || size=2048
sudo rm -f -- "$RAW"
sudo /usr/sbin/mke2fs -q -t ext4 -L rosemary-root -d "$S" "$RAW" "${size}M"
sudo chown "$(id -u):$(id -g)" "$RAW"
/usr/sbin/e2fsck -fn "$RAW" >/dev/null
img2simg "$RAW" "$OUT/userdata.img"
ls -l "$OUT/userdata.img"
