#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Build Image.gz, DTB, modules, the Debian kernel package and the reboot-mode
# program of the test boot system.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
TC=$TMP/cache/toolchain/$TOOLCHAIN
export PATH=$TMP/cache/bindgen/bin:$TC/bin:$PATH
# bindgen must use the same libclang as the compiler.
export LIBCLANG_PATH=$TC/lib
k() { make -C "$KSRC" O="$KOBJ" ARCH=arm64 LLVM="$TC/bin/" LOCALVERSION= "$@"; }
mkdir -p "$KOBJ"
cp "$KSRC/$KERNEL_DEFCONFIG" "$KOBJ/.config"
"$KSRC/scripts/kconfig/merge_config.sh" -m -O "$KOBJ" "$KOBJ/.config" "$DEVICE_DIR/$KERNEL_FRAGMENT" >/dev/null
k olddefconfig
grep -q '^CONFIG_RUST=y' "$KOBJ/.config" || { echo "Rust support lost from config" >&2; exit 1; }
rm -f -- "$TMP"/build/linux-*.deb
k -j"$(nproc)" Image.gz dtbs modules
# Packaging runs serially: parallel dtbs_install races on creating its target
# directory ("install: cannot create directory") on the CI host.
DEB_BUILD_PROFILES="pkg.linux-upstream.nokernelheaders pkg.linux-upstream.nokerneldbg" \
  k DPKG_FLAGS=-d KDEB_PKGVERSION="$VERSION_STAMP" bindeb-pkg
cp "$KOBJ/arch/arm64/boot/Image.gz" "$KOBJ/arch/arm64/boot/dts/$KERNEL_DTB" "$OUT/"
cp "$KOBJ/.config" "$OUT/kernel.config"
rm -f -- "$OUT"/linux-image-*.deb
cp "$TMP"/build/linux-image-*_arm64.deb "$OUT/"
# Built here, with this kernel's nolibc and UAPI headers and the same compiler.
k -s headers_install INSTALL_HDR_PATH="$TMP/build/uapi"
"$TC/bin/clang" --target="$TARGET" -fuse-ld=lld -static -nostdlib -ffreestanding -Os \
  -I"$TMP/build/uapi/include" -include "$KSRC/tools/include/nolibc/nolibc.h" \
  -o "$OUT/reboot-mode" "$DEVICE_DIR/Boot/Testboot/reboot-mode.c"
# Source revisions of this build. They stay with the outputs when those are cached.
{
  echo "kernel $KERNEL_URL $KERNEL_COMMIT"
  (cd "$ROOT" && sha256sum "$KERNEL_SOURCE"/Patches/*.patch "${DEVICE_DIR#"$ROOT"/}/$KERNEL_FRAGMENT")
  echo "toolchain $TOOLCHAIN sha256:$TOOLCHAIN_SHA256 bindgen $BINDGEN_VERSION"
  echo "kernel built from repository commit $(git -C "$ROOT" rev-parse HEAD)"
  [ ! -f "$TMP/host-packages" ] || sed 's/^/kernel host package /' "$TMP/host-packages"
} > "$OUT/kernel.SOURCES"
