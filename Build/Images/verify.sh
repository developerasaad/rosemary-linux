#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# verify.sh: offline checks of the flashable images in out/release/image, the set
# that is uploaded. Their contents must hold no key, password or private input.
# It does not replace booting them on the phone.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
fail() { echo "FAIL: $*" >&2; exit 1; }
I=$OUT/release/image
(cd "$I" && sha256sum --quiet -c SHA256SUMS) || fail checksums
W=$(sudo mktemp -d -p "$TMP/build" verify.XXXXXX)
sudo chown "$(id -u):$(id -g)" "$W"
cleanup() {
  ! mountpoint -q "$W/userdata" || sudo umount "$W/userdata"
  sudo rm -rf --one-file-system -- "$W"
}
trap cleanup EXIT
# Boot images: header, size and every file of the ramdisk.
python3 -B "$ROOT/Build/checks.py" bootimg "$I/boot.img" "$I/testboot.img" || fail "boot images"

# userdata: a clean file system with the expected label and contents.
RAW=$W/userdata.raw
simg2img "$I/userdata.img" "$RAW"
/usr/sbin/e2fsck -fn "$RAW" >/dev/null || fail "file system check"
[ "$(/usr/sbin/blkid -o value -s LABEL "$RAW")" = rosemary-root ] || fail "file system label"
mkdir "$W/userdata"
sudo mount -o ro,loop,noload "$RAW" "$W/userdata"
sudo python3 -B "$ROOT/Build/checks.py" root "$W/userdata" || fail "userdata.img holds private data or passwords"
# shellcheck disable=SC2016 # dpkg-query expands the format
status=$(dpkg-query --admindir="$W/userdata/var/lib/dpkg" -W -f '${db:Status-Abbrev}' "veyrune-device-$DEVICE_CODENAME")
[[ $status == ii* ]] || fail "device package not installed"
# The system: installed, started at boot, and the only graphical environment.
for package in veyrune veyrune-vetrio greetd; do
  # shellcheck disable=SC2016
  [[ $(dpkg-query --admindir="$W/userdata/var/lib/dpkg" -W -f '${db:Status-Abbrev}' "$package") == ii* ]] ||
    fail "$package not installed"
done
[ -L "$W/userdata/etc/systemd/system/display-manager.service" ] || fail "greetd is not the display manager"
[ -L "$W/userdata/etc/systemd/system/sockets.target.wants/veyrune-setup.socket" ] ||
  fail "first-run setup is not enabled"
grep -qx 'ID=veyrune' "$W/userdata/etc/os-release" || fail "os-release"
# shellcheck disable=SC2016
if dpkg-query --admindir="$W/userdata/var/lib/dpkg" -W -f '${Package}\n' |
  grep -E '^(phoc|phosh.*|squeekboard|cutefish.*|glacier.*|lipstick.*|sddm|lightdm|gdm3)$'; then
  fail "another graphical environment is installed"
fi
# The default system leaves out browsers, portals and diagnostic tools: APT installs them on request.
# shellcheck disable=SC2016
if dpkg-query --admindir="$W/userdata/var/lib/dpkg" -W -f '${Package}\n' |
  grep -xE 'chromium(-common|-sandbox)?|qt6-wayland|xdg-desktop-portal(-gtk)?|evtest|libdrm-tests|kmscube'; then
  fail "a package of the default system that is not part of it is installed"
fi
[ -L "$W/userdata/etc/systemd/system/multi-user.target.wants/rosemary-provision.socket" ] ||
  fail "key provisioning is not enabled"
echo "OK: userdata.img"
