#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Install to internal storage. ERASES userdata and replaces boot_a; touches nothing else.
# usage: Installer/install.sh FASTBOOT_SERIAL --erase-userdata [core|desktop]
set -euo pipefail
cd "$(dirname "$0")/.."
S=${1:?fastboot serial}
P=${3:-desktop}
[ "${2:-}" = --erase-userdata ] || { echo "refusing without --erase-userdata" >&2; exit 1; }
var() { fastboot -s "$S" getvar "$1" 2>&1 | awk -v k="$1:" '$0 ~ k {print $NF; exit}'; }
fastboot devices | grep -q "^${S}[[:space:]]" || { echo "device $S is not in fastboot" >&2; exit 1; }
[ "$(var product)" = secret ] || { echo "not a rosemary/secret device" >&2; exit 1; }
[ "$(var current-slot)" = a ] || { echo "active slot is not a (Kaeru is only on lk_a)" >&2; exit 1; }
[ "$(var unlocked)" = yes ] || { echo "bootloader is locked" >&2; exit 1; }
(cd out && grep -E " (boot|userdata)-$P\.img$" SHA256SUMS | sha256sum -c)
echo "userdata size reported by bootloader: $(var partition-size:userdata)"
fastboot -s "$S" flash userdata "out/userdata-$P.img"
fastboot -s "$S" flash boot_a "out/boot-$P.img"
fastboot -s "$S" reboot
