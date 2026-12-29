#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Test boot image: kernel plus a small initramfs that runs from RAM.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
EXT=$TMP/build/testboot-extract
R=$TMP/build/testboot-root
KEY=$ROOT/private/dev_ed25519
[ -f "$KEY" ] || ssh-keygen -q -t ed25519 -N '' -C rosemary-dev -f "$KEY"
if [ ! -x "$EXT/usr/sbin/dropbear" ]; then
  rm -rf -- "$EXT"
  mkdir -p "$EXT"
  # mmdebstrap needs root: its user-namespace mode cannot traverse a 0700 home directory.
  sudo TMPDIR="$TMPDIR" mmdebstrap --mode=root --architectures=arm64 --variant=extract \
    --include=libc6,busybox-static,dropbear-bin,libtomcrypt1,libtommath1,libgmp10,zlib1g,libcrypt1 \
    "$DEBIAN_SUITE" "$EXT.tar" "$DEBIAN_MIRROR"
  tar -C "$EXT" -xf "$EXT.tar" --exclude='./dev/*'
  sudo rm -- "$EXT.tar"
fi
rm -rf -- "$R"
mkdir -p "$R"/{bin,proc,sys,dev,tmp,run,etc,lib,root/.ssh,usr/sbin,usr/lib/aarch64-linux-gnu}
cp "$EXT/usr/bin/busybox" "$R/bin/"
TC=$TMP/cache/toolchain/$TOOLCHAIN/bin
[ -d "$TMP/build/uapi/include" ] || make -s -C "$KSRC" ARCH=arm64 LLVM="$TC/" O="$TMP/build/uapi-obj" INSTALL_HDR_PATH="$TMP/build/uapi" headers_install
"$TC/clang" --target="$TARGET" -fuse-ld=lld -static -nostdlib -ffreestanding -Os \
  -I"$TMP/build/uapi/include" -include "$KSRC/tools/include/nolibc/nolibc.h" \
  -o "$R/bin/reboot-mode" "$DEVICE_DIR/Boot/Testboot/reboot-mode.c"
cp "$EXT/usr/sbin/dropbear" "$R/usr/sbin/"
for l in ld-linux-aarch64.so.1 libc.so.6 libtomcrypt.so.1 libtommath.so.1 libgmp.so.10 libz.so.1 libcrypt.so.1 libnss_files.so.2; do
  cp -L "$EXT/usr/lib/aarch64-linux-gnu/$l" "$R/usr/lib/aarch64-linux-gnu/"
done
ln -s ../usr/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1 "$R/lib/"
ln -s ../usr/lib/aarch64-linux-gnu "$R/lib/aarch64-linux-gnu"
echo 'root:x:0:0:root:/root:/bin/sh' > "$R/etc/passwd"
echo 'root:x:0:' > "$R/etc/group"
echo /bin/sh > "$R/etc/shells"
cp "$KEY.pub" "$R/root/.ssh/authorized_keys"
chmod 700 "$R/root" "$R/root/.ssh"
chmod 600 "$R/root/.ssh/authorized_keys"
cp "$DEVICE_DIR/Boot/Testboot/udhcpd.conf" "$R/etc/"
install -m755 "$DEVICE_DIR/Boot/Testboot/init" "$R/init"
# The panel needs the MIPI DSI PHY, which the upstream config builds as a module.
KVER=$(cat "$KOBJ/include/config/kernel.release")
M=$R/lib/modules/$KVER
mkdir -p "$M"
cp "$(find "$KOBJ/drivers/phy/mediatek" -name 'phy-mtk-mipi-dsi-drv.ko')" "$M/"
cp "$KOBJ/modules.order" "$KOBJ/modules.builtin" "$KOBJ/modules.builtin.modinfo" "$M/"
/sbin/depmod -b "$R" "$KVER"
# Fail the build if the SSH server cannot load its libraries.
sudo chroot "$R" /usr/sbin/dropbear -V
(cd "$R" && find . | cpio -o -H newc -R 0:0 --quiet | gzip -9) > "$TMP/build/testboot.cpio.gz"
"$ROOT/Build/Images/bootimg.sh" "$TMP/build/testboot.cpio.gz" "$OUT/testboot.img"
