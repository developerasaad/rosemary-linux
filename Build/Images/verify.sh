#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# verify.sh [core|desktop]: offline checks of the built images. It does not
# replace booting them on the phone.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
# shellcheck source=packages/cutefish.lock
. "$ROOT/packages/cutefish.lock"
PROFILE=${1:-desktop}
fail() { echo "FAIL: $*" >&2; exit 1; }

(cd "$OUT" && sha256sum --quiet -c SHA256SUMS) || fail checksums
[ "$(head -c 8 "$OUT/boot-$PROFILE.img")" = 'ANDROID!' ] || fail "boot image header"

RAW=$TMP/build/verify.raw
simg2img "$OUT/userdata-$PROFILE.img" "$RAW"
/usr/sbin/e2fsck -fn "$RAW" >/dev/null || fail "file system check"
fs() { /usr/sbin/debugfs -R "$1" "$RAW" 2>/dev/null; }
has() { fs "stat $1" | grep -q '^Inode:' || fail "missing $1"; }

has /usr/sbin/rosemary-boot-update
has /usr/share/alsa/ucm2/conf.d/mt6785_mt6359/mt6785_mt6359.conf
has /root/.ssh/authorized_keys
has /usr/lib/firmware/mediatek/mt6785/scp-ext.img
fs "ls -p /etc/ssh" | grep -q ssh_host_ && fail "image contains SSH host keys"
fs "cat /etc/shadow" | grep -q '^root:\$' && fail "root has a password"
status=$(fs "cat /var/lib/dpkg/status")
installed() { awk -v p="$1" '$1=="Package:"{f=$2==p} f && $1=="Version:"{print $2}' <<<"$status"; }
[ -n "$(installed "veyrune-device-$DEVICE_CODENAME")" ] || fail "device package not installed"
if [ "$PROFILE" = desktop ]; then
  [ "$(installed cutefish-compositor)" = "$CUTEFISH_COMPOSITOR_VERSION" ] || fail "compositor is not the patched build"
  [ -n "$(installed rosemary-keyboard)" ] || fail "keyboard not installed"
  has /etc/systemd/system/display-manager.service
  fs "cat /etc/apt/sources.list" | grep -q /device/desktop/ && fail "build host path in apt sources"
fi
rm -- "$RAW"

git -C "$ROOT" ls-files | grep -Eq '^(private|out|\.temporary)/|\.img$' && fail "private or generated files are tracked by git"
echo "OK: $PROFILE images pass offline checks"
