#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Flash.sh DIR PARTITION=IMAGE... [--serial SERIAL] [--write] [--erase-userdata]
#
# Write images from a CI image artifact or a Snapshot.sh directory over Fastboot.
# Without --write it only checks. Only partitions that the device profile lists as
# writable are accepted, and userdata also needs --erase-userdata. Examples:
#   Flash.sh out/image boot_a=boot.img userdata=userdata.img   new installation
#   Flash.sh out/image boot_a=testboot.img                     test boot system
#   Flash.sh SNAPSHOT boot_a=boot_a-partition.img              roll back
# shellcheck source=Installer/common.sh
. "$(dirname "$0")/common.sh"
usage="usage: Flash.sh DIR PARTITION=IMAGE... [--serial SERIAL] [--write] [--erase-userdata]"
[ $# -ge 2 ] || die "$usage"
[ -d "$1" ] || [[ $1 =~ ^[0-9]+$ ]] || die "$usage"
source=$1
shift
serial=
write=
erase=
pairs=()
while [ $# -gt 0 ]; do
  case $1 in
    --serial) [ $# -ge 2 ] || die "$usage"; serial=$2; shift ;;
    --write) write=1 ;;
    --erase-userdata) erase=1 ;;
    -*) die "$usage" ;;
    *=*) pairs+=("$1") ;;
    *) die "$usage" ;;
  esac
  shift
done
[ ${#pairs[@]} -gt 0 ] || die "$usage"
artifacts=$(artifact_dir "$source" veyrune-image)
load_device "$artifacts"

# image_size FILE: bytes the image occupies once written.
image_size() {
  python3 - "$1" <<'EOF'
import os, struct, sys
with open(sys.argv[1], "rb") as image:
    header = image.read(28)
if header[:4] == b"\x3a\xff\x26\xed":  # Android sparse image
    block, blocks = struct.unpack_from("<II", header, 12)
    print(block * blocks)
else:
    print(os.path.getsize(sys.argv[1]))
EOF
}
magic() { od -An -tx1 -N "$2" "$1" | tr -d ' \n'; }

for pair in "${pairs[@]}"; do
  partition=${pair%%=*}
  image=${pair#*=}
  # shellcheck disable=SC2086 # the list is split into arguments
  guard partition "$partition" $BOOT_WRITABLE || die "$partition is not a partition this device allows"
  [[ $image =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ]] || die "$image: name a file inside $artifacts"
  listed "$artifacts" "$image" || die "$image is not covered by the checksums of $artifacts"
  case $partition in
    "$BOOT_PARTITION")
      [ "$(magic "$artifacts/$image" 8)" = 414e44524f494421 ] || die "$image is not a boot image" ;;
    userdata)
      [ "$(magic "$artifacts/$image" 4)" = 3aff26ed ] || die "$image is not a sparse file system image" ;;
    *) die "no image format is known for $partition" ;;
  esac
done

FASTBOOT=$(command -v fastboot || echo "$HOME/platform-tools/fastboot")
[ -x "$FASTBOOT" ] || die "fastboot not found"
if [ -z "$serial" ]; then
  devices=$("$FASTBOOT" devices | awk '$2 == "fastboot" {print $1}')
  [ -n "$devices" ] || die "no device in Fastboot (hold Power + Volume Down)"
  [ "$(wc -l <<<"$devices" | tr -d ' ')" = 1 ] || die "several devices; pass --serial"
  serial=$devices
fi
"$FASTBOOT" devices | awk -v s="$serial" '$1 == s {found = 1} END {exit !found}' ||
  die "device $serial is not in Fastboot"
var() { "$FASTBOOT" -s "$serial" getvar "$1" 2>&1 | awk -v k="$1:" '$1 == k {v = $2} END {print v}'; }
product=$(var product)
[ "$product" = "$BOOT_FASTBOOT_PRODUCT" ] || die "product is '$product', expected '$BOOT_FASTBOOT_PRODUCT'"
slot=$(var current-slot)
[ "$slot" = "$BOOT_SLOT" ] || die "active slot is '$slot', expected '$BOOT_SLOT'"
[ "$(var unlocked)" = yes ] || die "the bootloader is not unlocked"

echo "Device:      $DEVICE_CODENAME (product $product, slot $slot, serial $serial)"
erases=
for pair in "${pairs[@]}"; do
  partition=${pair%%=*}
  image=${pair#*=}
  size=$(image_size "$artifacts/$image")
  limit=$(var "partition-size:$partition")
  [[ $limit =~ ^(0x)?[0-9a-fA-F]+$ ]] || die "the bootloader reports no size for $partition"
  limit=$((16#${limit#0x}))
  [ "$size" -le "$limit" ] || die "$image needs $size bytes, $partition has $limit"
  sum=$(shasum -a 256 "$artifacts/$image")
  echo "Overwrite:   $partition with $artifacts/$image"
  echo "             $size bytes, sha256 ${sum%% *}"
  [ "$partition" != userdata ] || erases=1
done
[ -z "$erases" ] || echo "Consequence: everything on userdata is erased: the system, accounts and files."
echo "Recovery:    flash a saved boot image to $BOOT_PARTITION from Fastboot. Saved images:"
found=
for saved in "$PRIVATE/recovery/boot/$DEVICE_CODENAME-boot.img" "$PRIVATE"/recovery/snapshots/*/"$BOOT_PARTITION"-partition.img; do
  [ ! -f "$saved" ] || { echo "             $saved"; found=1; }
done
[ -n "$found" ] || echo "             none found in $PRIVATE/recovery"

if [ -z "$write" ]; then
  echo "Checks passed. Nothing was written; add --write to flash."
  exit 0
fi
[ -z "$erases" ] || [ -n "$erase" ] || die "writing userdata also needs --erase-userdata"
# userdata first, so that the new kernel never starts on the old file system.
for wanted in userdata "$BOOT_PARTITION"; do
  for pair in "${pairs[@]}"; do
    [ "${pair%%=*}" = "$wanted" ] || continue
    "$FASTBOOT" -s "$serial" flash "$wanted" "$artifacts/${pair#*=}"
  done
done
"$FASTBOOT" -s "$serial" reboot
