#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# check.sh DEB: ownership, permissions, conffiles and maintainer scripts of a
# built package.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
deb=${1:?package}
name=$(dpkg-deb -f "$deb" Package)
fail() { echo "FAIL: $name: $*" >&2; exit 1; }
list=$(dpkg-deb -c "$deb")
control=$(mktemp -d)
trap 'rm -rf -- "$control"' EXIT
dpkg-deb -e "$deb" "$control"

bad=$(awk '$2 != "root/root" || ($1 !~ /^l/ && (substr($1,6,1) == "w" || substr($1,9,1) == "w"))' <<<"$list")
[ -z "$bad" ] || fail "wrong owner or writable by others:"$'\n'"$bad"

# Every file below /etc must be a conffile, so an upgrade keeps local changes.
while read -r path; do
  grep -qxF "$path" "$control/conffiles" 2>/dev/null || fail "$path is not a conffile"
done < <(awk '$1 ~ /^-/ && $6 ~ /^\.\/etc\// {print substr($6, 2)}' <<<"$list")

for script in preinst postinst prerm postrm; do
  [ -f "$control/$script" ] || continue
  if grep -nE 'deb-systemd-invoke|invoke-rc\.d|systemctl .*(re)?start' "$control/$script"; then
    fail "$script starts or restarts a service"
  fi
done

if [ "$name" = "veyrune-device-$DEVICE_CODENAME" ]; then
  mode() { awk -v p=".$1" '$6 == p {print $1}' <<<"$list"; }
  # The package installs the device file tree with the modes recorded in git.
  # base-files owns the three files that only images receive.
  configuration=${DEVICE_DIR#"$ROOT"/}/Configuration
  while read -r gitmode _ _ file; do
    path=${file#"$configuration"}
    case $path in /etc/fstab | /etc/hostname | /etc/hosts)
      [ -z "$(mode "$path")" ] || fail "$path belongs to base-files"
      continue ;;
    esac
    expected=-rw-r--r--
    [ "$gitmode" != 100755 ] || expected=-rwxr-xr-x
    [ "$(mode "$path")" = "$expected" ] || fail "$path has mode '$(mode "$path")', expected $expected"
  done < <(git -C "$ROOT" ls-files -s -- "$configuration")
  [ -n "$(mode /usr/share/alsa/ucm2/conf.d/mt6785_mt6359/mt6785_mt6359.conf)" ] || fail "audio profile missing"
  device=$(dpkg-deb --fsys-tarfile "$deb" | tar -xO ./etc/veyrune/device.ini)
  grep -xF "scale=$SYSTEM_SCALE" <<<"$device" >/dev/null || fail "device.ini does not set the display scale"
  grep -xF "led=$SYSTEM_FLASHLIGHT" <<<"$device" >/dev/null || fail "device.ini does not name the flashlight"
fi
if [ "$name" = veyrune-vetrio ]; then
  dpkg-deb -x "$deb" "$control/files"
  assets=$control/files/usr/share/veyrune-vetrio
  for file in LICENSE NOTICE THIRD_PARTY_NOTICES.md index.tsv; do
    [ -s "$assets/$file" ] || fail "$file is missing"
  done
  [ -s "$control/files/usr/share/doc/$name/copyright" ] || fail "copyright is missing"
  # SHA256SUMS holds the release's checksums: no icon was changed, none added.
  (cd "$assets" && sha256sum --quiet -c SHA256SUMS) || fail "icons differ from the release"
  [ "$(find "$assets" -name '*.png' -o -name '*.svg' | wc -l)" -eq "$(wc -l <"$assets/SHA256SUMS")" ] ||
    fail "has icons that SHA256SUMS does not list"
  echo "$name: $(wc -l <"$assets/SHA256SUMS") icons, $(du -sk "$assets" | cut -f1) KiB installed," \
    "$(stat -c %s "$deb") bytes packaged"
fi
if [ "$name" = veyrune ]; then
  for path in /usr/libexec/veyrune/veyrune /usr/libexec/veyrune/veyrune-setup \
    /usr/libexec/veyrune/veyrune-settings /usr/libexec/veyrune/veyrune-terminal \
    /usr/share/applications/org.veyrune.Settings.desktop /usr/share/applications/org.veyrune.Terminal.desktop \
    /usr/libexec/veyrune/veyrune-files /usr/share/applications/org.veyrune.Files.desktop \
    /usr/share/applications/org.veyrune.Trash.desktop \
    /usr/libexec/veyrune/veyrune-session /usr/libexec/veyrune/veyrune-greeter \
    /usr/libexec/veyrune/veyrune-console /usr/libexec/veyrune/veyrune-theme \
    /usr/lib/systemd/system/veyrune-theme.socket /usr/lib/systemd/system/veyrune-theme@.service \
    /usr/lib/systemd/system/veyrune-setup.socket /etc/veyrune/greetd.toml /etc/pam.d/veyrune-lock; do
    [ -n "$(awk -v p=".$path" '$6 == p' <<<"$list")" ] || fail "$path is missing"
  done
  [ -n "$(awk -v p="./usr/share/doc/$name/copyright" '$6 == p && $3 > 0' <<<"$list")" ] ||
    fail "copyright is missing"
  depends=$(dpkg-deb -f "$deb" Depends | sed 's/[,|]/\n/g' | awk '{print $1}')
  for package in libc6 libnm0 libpulse0 libpam0g libvterm0 libwlroots-0.18 libegl-mesa0 \
    libgl1-mesa-dri fonts-inter greetd veyrune-vetrio veyrune-device; do
    grep -qxF "$package" <<<"$depends" || fail "does not depend on $package"
  done
  ! grep -qE '^(phoc|squeekboard|cutefish.*|glacier.*)$' <<<"$depends" || fail "depends on a removed environment"
  # Recommended packages are not installed, so none of them may be declared or required.
  [ -z "$(dpkg-deb -f "$deb" Recommends)" ] || fail "declares recommended packages"
  ! grep -qxE 'chromium(-common|-sandbox)?|qt6-wayland|xdg-desktop-portal(-gtk)?|evtest|libdrm-tests|kmscube' \
    <<<"$depends" || fail "depends on a package that is not part of the default system"
fi
echo "OK: ${deb##*/}"
