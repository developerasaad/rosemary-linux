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
  dpkg-deb --fsys-tarfile "$deb" | tar -xO ./etc/veyrune/phoc.ini |
    grep -xF "scale = $SYSTEM_SCALE" >/dev/null || fail "phoc.ini does not set the display scale"
fi

if [ "$name" = phoc ]; then
  # shellcheck source=Build/Dependencies/Phoc/Source.lock
  . "$ROOT/Build/Dependencies/Phoc/Source.lock"
  [ "$(dpkg-deb -f "$deb" Version)" = "$PHOC_LOCAL_VERSION" ] || fail "not version $PHOC_LOCAL_VERSION"
  for path in /etc/apt/preferences.d/veyrune-phoc.pref \
    /usr/share/glib-2.0/schemas/50_veyrune-phoc.gschema.override; do
    [ -n "$(awk -v p=".$path" '$6 == p' <<<"$list")" ] || fail "$path is missing"
  done
  ! grep -qE '^Recommends:.*phosh' "$control/control" || fail "recommends phosh"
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
if [ "$name" = veyrune-shell ] || [ "$name" = veyrune-session ]; then
  [ -n "$(awk -v p="./usr/libexec/veyrune/$name" '$6 == p' <<<"$list")" ] || fail "$name is missing"
  [ -n "$(awk -v p="./usr/share/doc/$name/copyright" '$6 == p && $3 > 0' <<<"$list")" ] ||
    fail "copyright is missing"
  # What the binary links, as shlibs found it, and what it needs at run time only.
  needs="libc6 libegl-mesa0 libgl1-mesa-dri fonts-inter"
  if [ "$name" = veyrune-shell ]; then
    needs+=" libnm0 libpulse0 libpulse-mainloop-glib0 libpolkit-agent-1-0 librsvg2-2"
    needs+=" upower polkitd veyrune-vetrio"
  else
    needs+=" libpam0g phoc greetd squeekboard xwayland xdg-desktop-portal-gtk"
  fi
  depends=$(dpkg-deb -f "$deb" Depends | sed 's/[,|]/\n/g' | awk '{print $1}')
  for package in $needs; do
    grep -qxF "$package" <<<"$depends" || fail "does not depend on $package"
  done
fi
echo "OK: ${deb##*/}"
