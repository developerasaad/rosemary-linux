# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# shellcheck shell=bash
# Paths, the device profile and the pins, sourced by the build scripts.
# shellcheck disable=SC2034 # the variables are used by the sourcing scripts
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
TMP=$ROOT/.temporary
OUT=$ROOT/out
DEVICE_DIR=$ROOT/Devices/Xiaomi/Rosemary
# Debian packaging: the system's, the device's and the Vetrio resources'.
SYSTEM_PACKAGING=$ROOT/Packaging/System
DEVICE_PACKAGING=$ROOT/Packaging/Devices/Rosemary
VETRIO_PACKAGING=$ROOT/Packaging/Resources/Vetrio
# Package versions grow with the commit time, so APT upgrades earlier builds.
VERSION_STAMP=$(git -C "$ROOT" log -1 --format=%ct)
# A separate assignment, so that a bad profile stops the script.
profile=$(python3 "$ROOT/Build/manifest.py" "$DEVICE_DIR/Device.toml")
eval "$profile"
# shellcheck source=Kernel/Mt6785/Source.lock
. "$ROOT/$KERNEL_SOURCE/Source.lock"
# shellcheck source=Toolchain/Kernel.lock
. "$ROOT/Toolchain/Kernel.lock"
# shellcheck source=Toolchain/Sysroots/Trixie.lock
. "$ROOT/Toolchain/Sysroots/Trixie.lock"
KSRC=$TMP/src/mt6785-linux
KOBJ=$TMP/build/kernel
export TMPDIR=$TMP/tmp
# Needed on non-Debian hosts such as the CI runner.
KEYRING=/usr/share/keyrings/debian-archive-keyring.gpg
MMOPTS=()
[ ! -f "$KEYRING" ] || MMOPTS=(--keyring="$KEYRING")
mkdir -p "$TMP"/{src,cache,build,tmp} "$OUT"
