#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Fetch the pinned kernel source and toolchain.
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

# Cutefish sources for the patched compositor. The package build reads the
# pinned commit only, so local edits in the checkout do not matter.
. "$ROOT/packages/cutefish.lock"
checkout() {
  [ -d "$1/.git" ] || git clone -q --no-checkout "$2" "$1"
  if [ "$(git -C "$1" rev-parse HEAD)" != "$3" ] || [ -z "$(ls "$1")" ]; then
    git -C "$1" checkout -q "$3"
  fi
}
checkout "$TMP/src/cutefish-compositor" "$CUTEFISH_COMPOSITOR_URL" "$CUTEFISH_COMPOSITOR_COMMIT"
checkout "$TMP/src/cutefish-packaging" "$CUTEFISH_PACKAGING_URL" "$CUTEFISH_PACKAGING_COMMIT"
