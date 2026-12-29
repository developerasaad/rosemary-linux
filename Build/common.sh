# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
. "$ROOT/sources.lock"
TMP=$ROOT/.temporary
OUT=$ROOT/out
DEVICE_DIR=$ROOT/Devices/Xiaomi/Rosemary
KSRC=$TMP/src/mt6785-linux
KOBJ=$TMP/build/kernel
export TMPDIR=$TMP/tmp
# Needed on non-Debian hosts such as the CI runner.
KEYRING=/usr/share/keyrings/debian-archive-keyring.gpg
MMOPTS=()
[ ! -f "$KEYRING" ] || MMOPTS=(--keyring="$KEYRING")
mkdir -p "$TMP"/{src,cache,build,tmp} "$OUT"
