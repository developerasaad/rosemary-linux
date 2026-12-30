#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The single-quoted hooks are expanded by the shell that mmdebstrap starts.
# shellcheck disable=SC2016
# rootfs.sh: Debian arm64 root file system of the base system, kernel, device
# support and Veyrune, as out/rootfs-core.tar.zst.
# Holds nothing private: the Installer copies firmware, SSH key and account to the
# phone.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
KDEB=$(ls "$OUT"/linux-image-*_arm64.deb)
DDEB=$(ls "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb)
VDEB=$(ls "$OUT"/veyrune-vetrio_*_all.deb)
UDEB=$(ls "$OUT"/veyrune_*_arm64.deb)
PKGS=$(grep -v '^#' "$ROOT/Base/Packages/core.list" | grep . | paste -sd, -)
SOURCES=("deb $DEBIAN_MIRROR $DEBIAN_SUITE main"
  "deb $DEBIAN_MIRROR $DEBIAN_SUITE-updates main"
  "deb http://security.debian.org/debian-security $DEBIAN_SUITE-security main")

# $1 is the chroot; hooks run in this order.
HOOKS=(
  "cp $DEVICE_DIR/Configuration/etc/fstab $DEVICE_DIR/Configuration/etc/hostname $DEVICE_DIR/Configuration/etc/hosts \"\$1/etc/\""
  # The device package must be in place before the kernel, whose install builds the boot image.
  "upload $DDEB /tmp/device.deb"
  'chroot "$1" dpkg --force-confnew -i /tmp/device.deb'
  "upload $KDEB /tmp/kernel.deb"
  'chroot "$1" dpkg -i /tmp/kernel.deb'
  'chroot "$1" systemctl enable ssh-hostkeys.service rosemary-usb-gadget.service rosemary-provision.socket systemd-networkd.service'
  'chroot "$1" systemctl mask systemd-networkd-wait-online.service'
  'chroot "$1" update-alternatives --set regulatory.db /lib/firmware/regulatory.db-upstream'
  # Veyrune and its dependencies, from the same archive as the base system.
  "upload $VDEB /tmp/vetrio.deb"
  "upload $UDEB /tmp/veyrune.deb"
  'chroot "$1" apt-get update'
  'chroot "$1" env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends -o Dpkg::Options::=--force-confold /tmp/vetrio.deb /tmp/veyrune.deb'
  'chroot "$1" apt-get clean'
  'chroot "$1" systemctl enable greetd.service veyrune-setup.socket'
  'chroot "$1" systemctl set-default graphical.target'
  # The system names itself, and declares its Debian base.
  'rm -f "$1/etc/os-release" && printf "%s\n" "PRETTY_NAME=\"Veyrune 1.0 (Debian 13)\"" NAME=Veyrune ID=veyrune ID_LIKE=debian VERSION_ID=1.0 VERSION_CODENAME=trixie >"$1/etc/os-release"'
  'rm "$1/tmp/device.deb" "$1/tmp/kernel.deb" "$1/tmp/vetrio.deb" "$1/tmp/veyrune.deb"'
  'test -s "$1/boot/rosemary-boot.img"'
  'rm -f "$1"/etc/ssh/ssh_host_*'
)
args=()
for h in "${HOOKS[@]}"; do args+=(--customize-hook="$h"); done
sudo TMPDIR="$TMPDIR" mmdebstrap "${MMOPTS[@]}" --mode=root --architectures=arm64 --variant=minbase \
  --aptopt='APT::Install-Recommends "false"' --include="$PKGS" "${args[@]}" \
  "$DEBIAN_SUITE" "$OUT/rootfs-core.tar.zst" "${SOURCES[@]}"
sudo chown "$(id -u):$(id -g)" "$OUT/rootfs-core.tar.zst"
