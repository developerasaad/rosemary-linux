#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# rootfs.sh [core|desktop]: Debian arm64 root filesystem.
# Holds nothing private; image.sh adds firmware, SSH key and account.
. "$(dirname "$0")/../common.sh"
. "$ROOT/packages/cutefish.lock"
PROFILE=${1:-desktop}
case $PROFILE in core | desktop) ;; *) echo "unknown profile $PROFILE" >&2; exit 1 ;; esac
KDEB=$(ls "$OUT"/linux-image-*_arm64.deb)
DDEB=$(ls "$OUT/veyrune-device-$DEVICE_CODENAME"_*_all.deb)
PKGS=systemd-sysv,udev,dbus,libpam-systemd,network-manager,wpasupplicant,wireless-regdb,openssh-server
PKGS=$PKGS,systemd-timesyncd,initramfs-tools,mkbootimg,e2fsprogs,zstd
PKGS=$PKGS,kmod,iproute2,iputils-ping,ca-certificates,procps,less,bluez,alsa-ucm-conf,alsa-utils,evtest,libdrm-tests,kmscube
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
  'chroot "$1" systemctl enable ssh-hostkeys.service rosemary-usb-gadget.service systemd-networkd.service'
  'chroot "$1" systemctl mask systemd-networkd-wait-online.service'
  'chroot "$1" update-alternatives --set regulatory.db /lib/firmware/regulatory.db-upstream'
)

if [ "$PROFILE" = desktop ]; then
  CDEB=$(ls "$OUT"/cutefish-compositor_*+rosemary*_arm64.deb)
  BDEB=$(ls "$OUT"/rosemary-keyboard_*_arm64.deb)
  PKGS=$PKGS,libgtk-layer-shell0,$(grep -v '^#' "$ROOT/packages/desktop.list" | grep . | paste -sd,)
  SOURCES+=("deb [signed-by=$ROOT/device/desktop/etc/apt/keyrings/cutefish.asc] $CUTEFISH_REPO")
  ISOHOOKS=$TMP/src/cutefish-packaging/iso/config/hooks/normal
  HOOKS+=(
    # Replace the source line above, which names a path on the build host.
    'sed -i "/download.cutefish.org/d" "$1/etc/apt/sources.list"'
    "cp -r $ROOT/device/desktop/. \"\$1/\""
    "upload $CDEB /tmp/compositor.deb"
    "upload $BDEB /tmp/keyboard.deb"
    'chroot "$1" dpkg -i /tmp/compositor.deb /tmp/keyboard.deb'
    'rm "$1/tmp/compositor.deb" "$1/tmp/keyboard.deb"'
  )
  # Upstream's own post-install steps: display manager, launcher entries, services.
  for h in 0100-cutefish-dm 0110-fcitx5-entries 0130-network-services; do
    HOOKS+=("upload $ISOHOOKS/$h.hook.chroot /tmp/hook" 'chroot "$1" sh /tmp/hook')
  done
  HOOKS+=('rm "$1/tmp/hook"')
fi

HOOKS+=(
  'rm "$1/tmp/device.deb" "$1/tmp/kernel.deb"'
  'test -s "$1/boot/rosemary-boot.img"'
  'rm -f "$1"/etc/ssh/ssh_host_*'
)
args=()
for h in "${HOOKS[@]}"; do args+=(--customize-hook="$h"); done
sudo TMPDIR="$TMPDIR" mmdebstrap "${MMOPTS[@]}" --mode=root --architectures=arm64 --variant=minbase \
  --aptopt='APT::Install-Recommends "true"' --include="$PKGS" "${args[@]}" \
  "$DEBIAN_SUITE" "$OUT/rootfs-$PROFILE.tar.zst" "${SOURCES[@]}"
sudo chown "$(id -u):$(id -g)" "$OUT/rootfs-$PROFILE.tar.zst"
