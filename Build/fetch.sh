#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Fetch the pinned kernel source and toolchain.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
[ -d "$KSRC/.git" ] || git clone --filter=blob:none --no-checkout "$KERNEL_URL" "$KSRC"
if [ "$(git -C "$KSRC" rev-parse HEAD)" != "$KERNEL_COMMIT" ] || [ ! -f "$KSRC/Makefile" ]; then
  git -C "$KSRC" checkout -q "$KERNEL_COMMIT"
fi
for p in "$ROOT/$KERNEL_SOURCE"/Patches/*.patch; do
  git -C "$KSRC" apply --reverse --check "$p" 2>/dev/null || git -C "$KSRC" apply "$p"
done

# "fetch.sh sources" skips the toolchain.
if [ "${1:-}" != sources ]; then
cd "$TMP/cache"
if [ ! -x "toolchain/$TOOLCHAIN/bin/clang" ]; then
  curl -fSL -C - -O "$TOOLCHAIN_URL/$TOOLCHAIN.tar.xz"
  echo "$TOOLCHAIN_SHA256  $TOOLCHAIN.tar.xz" | sha256sum -c
  mkdir -p toolchain && tar -C toolchain -xf "$TOOLCHAIN.tar.xz"
fi
if [ ! -x "bindgen/bin/bindgen" ]; then
  # Debian's bindgen 0.71 miscompiles bindings with libclang >= 22.
  CARGO_HOME=$TMP/cache/cargo PATH=$TMP/cache/toolchain/$TOOLCHAIN/bin:$PATH \
    cargo install --locked --root "$TMP/cache/bindgen" bindgen-cli --version "$BINDGEN_VERSION"
fi
fi
