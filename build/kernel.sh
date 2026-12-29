#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Build Image.gz, DTB, modules and the Debian kernel package.
. "$(dirname "$0")/common.sh"
TC=$TMP/cache/toolchain/$TOOLCHAIN
export PATH=$TMP/cache/bindgen/bin:$TC/bin:$PATH
# bindgen must use the same libclang as the compiler.
export LIBCLANG_PATH=$TC/lib
k() { make -C "$KSRC" O="$KOBJ" ARCH=arm64 LLVM="$TC/bin/" LOCALVERSION= "$@"; }
mkdir -p "$KOBJ"
cp "$KSRC/configs/mt6785-rosemary.config" "$KOBJ/.config"
"$KSRC/scripts/kconfig/merge_config.sh" -m -O "$KOBJ" "$KOBJ/.config" "$ROOT/kernel/rosemary.fragment" >/dev/null
k olddefconfig
grep -q '^CONFIG_RUST=y' "$KOBJ/.config" || { echo "Rust support lost from config" >&2; exit 1; }
rm -f -- "$TMP"/build/linux-*.deb
k -j"$(nproc)" Image.gz dtbs modules
# Packaging runs serially: parallel dtbs_install races on creating its target
# directory ("install: cannot create directory") on the CI host.
DEB_BUILD_PROFILES="pkg.linux-upstream.nokernelheaders pkg.linux-upstream.nokerneldbg" \
  k DPKG_FLAGS=-d KDEB_PKGVERSION=5 bindeb-pkg
cp "$KOBJ/arch/arm64/boot/Image.gz" "$KOBJ/arch/arm64/boot/dts/mediatek/mt6785-xiaomi-rosemary.dtb" "$OUT/"
cp "$KOBJ/.config" "$OUT/kernel.config"
rm -f -- "$OUT"/linux-image-*.deb
cp "$TMP"/build/linux-image-*_arm64.deb "$OUT/"
