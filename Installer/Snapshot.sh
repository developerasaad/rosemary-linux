#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Snapshot.sh PACKAGES_DIR|RUN_ID [--paths FILE]
#
# Save what is needed to roll the phone back to private/recovery/snapshots/TIME:
# the boot partition, kernel files, kernel config, /etc and the package state.
# --paths names further files to save, one absolute path per line. Reads the
# phone only. The snapshot holds host keys and Wi-Fi credentials: never share it.
# Prints the snapshot directory.
# The single-quoted commands are expanded by the shell on the phone.
# shellcheck disable=SC2016
# shellcheck source=Installer/common.sh
. "$(dirname "$0")/common.sh"
usage="usage: Snapshot.sh PACKAGES_DIR|RUN_ID [--paths FILE]"
[ $# -ge 1 ] || die "$usage"
source=$1
shift
paths=
if [ $# -gt 0 ]; then
  [[ $# -eq 2 && $1 = --paths && -f $2 ]] || die "$usage"
  paths=$2
fi
artifacts=$(artifact_dir "$source" veyrune-packages)
load_device "$artifacts"
require_device
release=$(phone 'uname -r')
[[ $release =~ ^[A-Za-z0-9._+-]+$ ]] || die "unexpected kernel release '$release'"

umask 077
S=$PRIVATE/recovery/snapshots/$(date -u +%Y%m%dT%H%M%SZ)
[ ! -e "$S" ] || die "$S already exists"
mkdir -p "$S"

# save FILE COMMAND: store the output of a command on the phone.
save() {
  phone "$2" >"$S/$1" || die "could not save $1"
  [ -s "$S/$1" ] || die "$1 is empty"
}

part=/dev/disk/by-partlabel/$BOOT_PARTITION
image=$BOOT_PARTITION-partition.img
note "boot partition"
expected=$(phone "sha256sum $part")
save "$image" "dd if=$part bs=1M status=none"
actual=$(shasum -a 256 "$S/$image")
[ "${actual%% *}" = "${expected%% *}" ] || die "$image does not match $part"
[ "$(head -c 8 "$S/$image")" = 'ANDROID!' ] || die "$part holds no boot image"
if ! phone "f=/boot/$DEVICE_CODENAME-boot.img; cmp -s -n \$(stat -c %s \$f) \$f $part"; then
  note "warning: $part differs from /boot/$DEVICE_CODENAME-boot.img; the partition is what was saved"
fi

note "kernel files and configuration"
save kernel-files.tar.gz "tar -C / --numeric-owner -czf - boot usr/lib/modules/$release usr/lib/linux-image-$release"
save running-config.gz "if [ -f /proc/config.gz ]; then cat /proc/config.gz; else gzip -c /boot/config-$release; fi"

note "/etc and package state"
save etc.tar.gz 'tar -C / --numeric-owner --xattrs --acls -czf - etc'
save packages.tsv 'dpkg-query -W -f "\${db:Status-Abbrev}\t\${Package}\t\${Version}\t\${Architecture}\n"'
save dpkg-status.gz 'gzip -c /var/lib/dpkg/status'
save manual.txt 'apt-mark showmanual'
phone 'apt-mark showhold' >"$S/held.txt"
phone 'dpkg-divert --list' >"$S/diversions.txt"
save units.txt 'uname -a; systemctl list-unit-files --no-pager; systemctl --failed --no-pager 2>/dev/null || true'

if [ -n "$paths" ]; then
  note "files that the new packages replace"
  # Only the named files that exist, never their directories.
  phone 'cd / && while IFS= read -r p; do p=${p#/}; if [ -e "$p" ] || [ -L "$p" ]; then echo "$p"; fi; done |
    tar --numeric-owner --no-recursion -czf - -T -' <"$paths" >"$S/overwritten-files.tar.gz" ||
    die "could not save the replaced files"
fi
for archive in "$S"/*.gz; do gzip -t "$archive" || die "$archive is damaged"; done

cp "$artifacts/device.env" "$S/"
at="ssh -i $KEY -o UserKnownHostsFile=$KNOWN_HOSTS root@$PHONE"
cat >"$S/RESTORE.txt" <<EOF
Snapshot of $PHONE, kernel $release. Run from the repository root.

1. The phone does not boot: hold Power + Volume Down for Fastboot, then
     Installer/Flash.sh $S $BOOT_PARTITION=$image --write
   or  fastboot flash $BOOT_PARTITION $S/$image && fastboot reboot
2. Restore the kernel files, which a new kernel package with the same release
   name overwrites (do not run update-initramfs afterwards):
     $at 'tar -C / --numeric-owner -xzpf -' < $S/kernel-files.tar.gz
     $at 'depmod $release && reboot'
3. Undo a device package installation (only if overwritten-files.tar.gz exists):
     $at 'apt-get remove veyrune-device-$DEVICE_CODENAME'
     $at 'tar -C / --numeric-owner -xzpf -' < $S/overwritten-files.tar.gz
4. Restore single files of /etc: extract beside the live one and copy back.
     $at 'mkdir -p -m 700 /root/etc-restore && tar -C /root/etc-restore -xzpf -' < $S/etc.tar.gz
EOF
(cd "$S" && shasum -a 256 -- * >../.sums && mv ../.sums SHA256SUMS)
note "snapshot saved; restore commands are in $S/RESTORE.txt"
echo "$S"
