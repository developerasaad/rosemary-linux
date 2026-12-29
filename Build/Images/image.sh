#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# image.sh [core|desktop]: flashable images from out/rootfs-PROFILE.tar.zst
# plus the private inputs, which never leave this machine.
#   out/boot-PROFILE.img      for boot_a
#   out/userdata-PROFILE.img  Android sparse ext4 image for userdata (grown on first boot)
# Optional private/account (one line, "name:password-hash") creates a sudo user.
# Make the hash with: openssl passwd -6
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
PROFILE=${1:-desktop}
KEY=$ROOT/private/dev_ed25519.pub
FW=$ROOT/private/firmware/vendor
# Files read from this phone's own partitions (factory Wi-Fi/Bluetooth addresses).
DEVFW=$ROOT/private/firmware/device
ACCOUNT=$ROOT/private/account
RAW=$TMP/build/userdata.raw
for f in "$KEY" "$FW" "$DEVFW"; do [ -e "$f" ] || { echo "missing $f" >&2; exit 1; }; done

S=$(sudo mktemp -d -p "$TMP/build" stage.XXXXXX)
trap 'sudo rm -rf --one-file-system -- "$S"; rm -f -- "$RAW"' EXIT
sudo chmod 755 "$S"
zstd -q -dc "$OUT/rootfs-$PROFILE.tar.zst" | sudo tar -x --numeric-owner --xattrs --xattrs-include='*' -C "$S"
sudo cp -r --no-preserve=ownership "$FW/." "$DEVFW/." "$S/usr/lib/firmware/"
sudo install -d -m700 "$S/root/.ssh"
sudo install -m600 "$KEY" "$S/root/.ssh/authorized_keys"
if [ -f "$ACCOUNT" ]; then
  IFS=: read -r user hash < "$ACCOUNT"
  [[ $user =~ ^[a-z][a-z0-9_-]*$ && $hash =~ ^\$[A-Za-z0-9./\$=,]+$ ]] ||
    { echo "private/account must be name:password-hash" >&2; exit 1; }
  sudo useradd --prefix "$S" -m -s /bin/bash -G sudo,audio,video -p "$hash" "$user"
else
  echo "note: no private/account; the image has no desktop user (create one over SSH)" >&2
fi

cp "$S/boot/rosemary-boot.img" "$OUT/boot-$PROFILE.img"
# Room for the content plus a third, at least 2 GiB.
size=$(($(sudo du -sm "$S" | cut -f1) * 4 / 3 + 1))
[ "$size" -ge 2048 ] || size=2048
rm -f -- "$RAW"
sudo /usr/sbin/mke2fs -q -t ext4 -L rosemary-root -d "$S" "$RAW" "${size}M"
sudo chown "$(id -u):$(id -g)" "$RAW"
/usr/sbin/e2fsck -fn "$RAW" >/dev/null
img2simg "$RAW" "$OUT/userdata-$PROFILE.img"
(cd "$OUT" && sha256sum -- *-*.img > SHA256SUMS)
