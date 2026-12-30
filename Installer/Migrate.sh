#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Migrate.sh PACKAGES_DIR|RUN_ID [--apply]
#
# Remove the earlier graphical environments from an installed phone and make
# Veyrune its only one. Run Deploy.sh --apply first, which installs Veyrune.
# Without --apply it shows what would change and changes nothing. Accounts and
# home directories stay. After the listed packages, the dependencies that nothing
# needs any more are removed too; the keyring, which holds saved passwords, stays.
# The boot partition is not written and nothing is rebooted.
# The single-quoted commands are expanded by the shell on the phone.
# shellcheck disable=SC2016
# shellcheck source=Installer/common.sh
. "$(dirname "$0")/common.sh"

usage="usage: Migrate.sh PACKAGES_DIR|RUN_ID [--apply]"
[ $# -ge 1 ] && [ $# -le 2 ] || die "$usage"
source=$1
apply=
if [ $# -eq 2 ]; then
  [ "$2" = --apply ] || die "$usage"
  apply=1
fi

# The packages of the earlier environments, and nothing that applications share.
LEGACY='^(cutefish-.*|glacier-.*|libglacierapp|nemo-.*|lipstick.*|maliit-nemo-keyboard|qtquickcontrols-nemo|rosemary-glacier|xdg-desktop-portal-(cutefish|glacier)|phoc|squeekboard|veyrune-shell|veyrune-session|fcitx5.*|im-config|foot|mutter-common|libgmobile0|libgnome-desktop-3-20t64|feedbackd)$'
# Kept although only the earlier environments asked for them.
KEEP='gnome-keyring gnome-keyring-pkcs11 libpam-gnome-keyring'
# Never removed, whatever APT proposes.
ESSENTIAL='^(linux-image-.*|veyrune.*|greetd|network-manager|wpasupplicant|openssh-server|systemd|systemd-sysv|systemd-timesyncd|libpam-systemd|udev|initramfs-tools|mkbootimg|bluez|pipewire.*|wireplumber|chromium)$'

artifacts=$(artifact_dir "$source" veyrune-packages)
load_device "$artifacts"
require_device
W=$(mktemp -d)
trap 'rm -rf -- "$W"' EXIT

[[ $(phone "dpkg-query -W -f '\${db:Status-Abbrev}' veyrune 2>/dev/null || true") == ii* ]] ||
  die "Veyrune is not installed; run Deploy.sh --apply first"

phone "dpkg-query -W -f '\${db:Status-Abbrev} \${Package}\n'" |
  awk '$1 == "ii" || $1 == "rc" {print $2}' | grep -E "$LEGACY" >"$W/legacy" || true
names=$(tr '\n' ' ' <"$W/legacy")
declared=()
while IFS= read -r name; do
  [[ $name =~ ^[a-z0-9][a-z0-9+.-]*$ ]] || die "unexpected package name: $name"
  declared+=(--declared "$name")
done <"$W/legacy"

if [ -n "$names" ]; then
  note "APT plan for the listed packages"
  phone "LC_ALL=C apt-get -s purge $names" >"$W/plan" || die "APT cannot plan the removal"
  cat "$W/plan"
  # Removing a listed package must not take anything else with it.
  guard removals "${declared[@]}" <"$W/plan" || die "refusing: nothing was changed"
  note "APT plan including the dependencies that nothing needs afterwards"
  phone "LC_ALL=C apt-get -s purge --autoremove $names" >"$W/full" || die "APT cannot plan the removal"
  awk '$1 == "Purg" || $1 == "Remv" {print $2}' "$W/full" | grep -vxF -f <(tr ' ' '\n' <<<"$KEEP") >"$W/all" || true
  tr '\n' ' ' <"$W/all"
  echo
  ! grep -E "$ESSENTIAL" "$W/all" | grep -vxF -f "$W/legacy" ||
    die "refusing: APT would remove a package that the system needs"
else
  note "no package of an earlier environment is installed"
fi
note "also: greetd becomes the display manager and os-release names Veyrune; the earlier APT"
note "sources, diversion and unowned files are removed; the boot partition is not written"
if [ -z "$apply" ]; then
  note "plan only: nothing was changed. Run again with --apply."
  exit 0
fi

note "saving a snapshot before the change"
: >"$W/paths"
snapshot=$("$INSTALLER/Snapshot.sh" "$artifacts" --paths "$W/paths") || die "no snapshot, so nothing was changed"

before=$(phone "sha256sum /dev/disk/by-partlabel/$BOOT_PARTITION")
if [ -n "$names" ]; then
  # Removing the splash theme would rebuild the initramfs and rewrite the boot
  # partition. The next kernel installation rebuilds it anyway.
  phone "cp -p /etc/initramfs-tools/update-initramfs.conf /root/update-initramfs.conf.before-migration &&
    trap 'mv /root/update-initramfs.conf.before-migration /etc/initramfs-tools/update-initramfs.conf' EXIT &&
    sed -i 's/^update_initramfs=.*/update_initramfs=no/' /etc/initramfs-tools/update-initramfs.conf &&
    apt-mark manual $KEEP >/dev/null 2>&1;
    DEBIAN_FRONTEND=noninteractive apt-get purge --autoremove -y $names" ||
    die "removal failed; do not reboot before reading the output. Snapshot: $snapshot"
fi
[ "$(phone "sha256sum /dev/disk/by-partlabel/$BOOT_PARTITION")" = "$before" ] ||
  die "$BOOT_PARTITION changed; do not reboot. Snapshot: $snapshot"
# After the removal: purging another display manager also removes the alias, even
# where it pointed at greetd.
phone 'systemctl daemon-reload && systemctl enable greetd.service veyrune-setup.socket &&
  systemctl set-default graphical.target &&
  [ "$(readlink -f /etc/systemd/system/display-manager.service)" = /usr/lib/systemd/system/greetd.service ]' ||
  die "greetd is not the display manager; do not reboot. Snapshot: $snapshot"

# Sources, keys and configuration that no package owns.
phone 'rm -f /etc/apt/sources.list.d/rosemary-glacier.list /etc/apt/sources.list.d/cutefish.list \
    /etc/apt/sources.list.d/cutefish-reef.sources /etc/apt/preferences.d/veyrune-phoc.pref
  rm -rf /var/cache/rosemary-glacier
  if dpkg-divert --list /usr/bin/cutefish-compositor | grep -q .; then
    dpkg-divert --no-rename --remove /usr/bin/cutefish-compositor
    rm -f /usr/bin/cutefish-compositor /usr/bin/cutefish-compositor.upstream
  fi
  find /etc /usr/bin /usr/local /usr/sbin /usr/share/keyrings /usr/lib/systemd /var/lib/rosemary \
    \( -iname "*cutefish*" -o -iname "*glacier*" -o -name "rosemary-keyboard*" -o -name "rosemary-session*" \) \
    2>/dev/null | sort -r | while IFS= read -r f; do
      dpkg -S "$f" >/dev/null 2>&1 || { echo "removing $f"; rm -rf -- "$f"; }
    done
  # As in an image: the system names itself and declares its Debian base.
  rm -f /etc/os-release
  printf "%s\n" "PRETTY_NAME=\"Veyrune 1.0 (Debian 13)\"" NAME=Veyrune ID=veyrune ID_LIKE=debian \
    VERSION_ID=1.0 VERSION_CODENAME=trixie >/etc/os-release
  systemctl daemon-reload' || die "cleanup failed. Snapshot: $snapshot"

audit=$(phone 'dpkg --audit')
[ -z "$audit" ] || die "dpkg reports problems: $audit"
note "migrated. Snapshot: $snapshot. Reboot to start Veyrune."
