#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# testboot.sh: out/testboot.img, the CI kernel with a small initramfs that runs
# from RAM. It holds no SSH key: it accepts one over the USB link with the same
# script as a new installation. Takes the kernel package, Image.gz, DTB and
# reboot-mode of the kernel build from out/.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
EXT=$TMP/build/testboot-extract
K=$TMP/build/testboot-kernel
R=$TMP/build/testboot-root
rm -rf -- "$EXT" "$K" "$R"
mkdir -p "$EXT" "$K" "$R"/{bin,proc,sys,dev,tmp,run,etc,lib,root/.ssh,usr/sbin,usr/lib/aarch64-linux-gnu}
# mmdebstrap needs root: its user-namespace mode cannot traverse a 0700 home directory.
sudo TMPDIR="$TMPDIR" mmdebstrap "${MMOPTS[@]}" --mode=root --architectures=arm64 --variant=extract \
  --include=libc6,busybox-static,dropbear-bin,libtomcrypt1,libtommath1,libgmp10,zlib1g,libcrypt1 \
  "$DEBIAN_SUITE" "$EXT.tar" "$DEBIAN_MIRROR"
tar -C "$EXT" -xf "$EXT.tar" --exclude='./dev/*'
sudo rm -- "$EXT.tar"
cp "$EXT/usr/bin/busybox" "$R/bin/"
install -m755 "$OUT/reboot-mode" "$R/bin/reboot-mode"
cp "$EXT/usr/sbin/dropbear" "$R/usr/sbin/"
for l in ld-linux-aarch64.so.1 libc.so.6 libtomcrypt.so.1 libtommath.so.1 libgmp.so.10 libz.so.1 libcrypt.so.1 libnss_files.so.2; do
  cp -L "$EXT/usr/lib/aarch64-linux-gnu/$l" "$R/usr/lib/aarch64-linux-gnu/"
done
ln -s ../usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1 "$R/lib/"
ln -s ../usr/lib/aarch64-linux-gnu "$R/lib/aarch64-linux-gnu"
echo 'root:x:0:0:root:/root:/bin/sh' > "$R/etc/passwd"
echo 'root:x:0:' > "$R/etc/group"
echo /bin/sh > "$R/etc/shells"
chmod 700 "$R/root" "$R/root/.ssh"
install -m755 "$DEVICE_DIR/Configuration/usr/sbin/rosemary-provision-key" "$R/usr/sbin/"
cp "$DEVICE_DIR/Boot/Testboot/udhcpd.conf" "$R/etc/"
install -m755 "$DEVICE_DIR/Boot/Testboot/init" "$R/init"
# The panel needs the MIPI DSI PHY, which the upstream config builds as a module.
dpkg-deb -x "$(ls "$OUT"/linux-image-*_arm64.deb)" "$K"
order=$(find "$K" -name modules.order -path '*/lib/modules/*')
modules=${order%/modules.order}
KVER=${modules##*/}
M=$R/lib/modules/$KVER
mkdir -p "$M"
phy=$(find "$modules/kernel/drivers/phy/mediatek" -name 'phy-mtk-mipi-dsi-drv.ko')
cp "$phy" "$modules/modules.order" "$modules/modules.builtin" "$modules/modules.builtin.modinfo" "$M/"
/sbin/depmod -b "$R" "$KVER"
# Fail the build if the SSH server cannot load its libraries.
sudo chroot "$R" /usr/sbin/dropbear -V
(cd "$R" && find . | cpio -o -H newc -R 0:0 --quiet | gzip -9) > "$TMP/build/testboot.cpio.gz"
"$ROOT/Build/Images/bootimg.sh" "$TMP/build/testboot.cpio.gz" "$OUT/testboot.img"
rm -rf -- "$EXT" "$K"
ls -l "$OUT/testboot.img"
