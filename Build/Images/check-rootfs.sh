#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# check-rootfs.sh PROFILE: check that the kernel and device packages installed in
# out/rootfs-PROFILE.tar.zst and that the boot image was built from them. Writes
# out/boot-PROFILE.img and out/rootfs-PROFILE.packages.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
PROFILE=${1:?profile}
NAME=veyrune-device-$DEVICE_CODENAME
fail() { echo "FAIL: $*" >&2; exit 1; }
W=$(sudo mktemp -d -p "$TMP/build" check.XXXXXX)
trap 'sudo rm -rf --one-file-system -- "$W"' EXIT
sudo chmod 755 "$W"
zstd -q -dc "$OUT/rootfs-$PROFILE.tar.zst" | sudo tar -x --numeric-owner -C "$W"
# dpkg-query formats are literal; it expands them itself.
query() { dpkg-query --admindir="$W/var/lib/dpkg" -W -f "$1" "${@:2}"; }

# shellcheck disable=SC2016
for deb in "$OUT"/linux-image-*_arm64.deb "$OUT/$NAME"_*_all.deb; do
  package=$(dpkg-deb -f "$deb" Package)
  version=$(dpkg-deb -f "$deb" Version)
  [ "$(query '${db:Status-Abbrev}${Version}' "$package")" = "ii $version" ] ||
    fail "$package $version is not installed"
done
audit=$(sudo chroot "$W" dpkg --audit)
[ -z "$audit" ] || fail "dpkg reports problems: $audit"
changed=$(sudo chroot "$W" dpkg --verify "$NAME")
[ -z "$changed" ] || fail "installed files differ from the package: $changed"
# One unit per call: with several, is-enabled succeeds if any one is enabled.
for unit in ssh-hostkeys.service rosemary-usb-gadget.service systemd-networkd.service; do
  sudo systemctl --root="$W" is-enabled --quiet "$unit" || fail "$unit is not enabled"
done
sudo awk -F: '$1 == "root" && $2 ~ /^[*!]/ {locked = 1} END {exit !locked}' "$W/etc/shadow" ||
  fail "root has a usable or empty password"

# The boot image must hold the installed kernel, initramfs, DTB and command line.
sudo python3 - "$W" "$KERNEL_DTB" <<'EOF'
import pathlib
import sys

root = pathlib.Path(sys.argv[1])
dtb = sys.argv[2]
image = (root / "boot/rosemary-boot.img").read_bytes()
[kernel] = root.glob("boot/vmlinuz-*")
release = kernel.name.removeprefix("vmlinuz-")
word = lambda offset: int.from_bytes(image[offset:offset + 4], "little")
assert image[:8] == b"ANDROID!", "not an Android boot image"
assert word(40) == 2, f"header version {word(40)}"
assert len(image) <= 64 * 1024 * 1024, "larger than the boot partition"
cmdline = (image[64:576].split(b"\0")[0] + image[608:1632].split(b"\0")[0]).decode()
assert cmdline == (root / "etc/rosemary/cmdline").read_text().strip(), f"command line: {cmdline}"
for part in [kernel, root / f"boot/initrd.img-{release}",
             root / f"usr/lib/linux-image-{release}/{dtb}"]:
    assert part.read_bytes() in image, f"{part.name} is not in the boot image"
print(f"boot image: {len(image)} bytes, kernel {release}")
EOF

cp "$W/boot/rosemary-boot.img" "$OUT/boot-$PROFILE.img"
# shellcheck disable=SC2016
query '${Package}\t${Version}\t${Architecture}\n' > "$OUT/rootfs-$PROFILE.packages"
echo "OK: $PROFILE root file system"
