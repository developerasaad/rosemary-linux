#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Migrate.sh PACKAGES_DIR|RUN_ID [--apply]
#
# Remove the earlier graphical environments from an installed phone and make
# Veyrune its only one. Run Deploy.sh --apply first, which installs Veyrune.
# Without --apply it shows what would change and changes nothing. Accounts, home
# directories and Debian's libraries stay; nothing is removed automatically
# beyond the listed packages. Nothing is rebooted.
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
LEGACY='^(cutefish-.*|glacier-.*|libglacierapp|nemo-.*|lipstick.*|maliit-nemo-keyboard|qtquickcontrols-nemo|rosemary-glacier|xdg-desktop-portal-(cutefish|glacier)|phoc|squeekboard|veyrune-shell|veyrune-session)$'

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
  note "APT plan"
  phone "LC_ALL=C apt-get -s purge $names" >"$W/plan" || die "APT cannot plan the removal"
  cat "$W/plan"
  # Removing a listed package must not take anything else with it.
  guard removals "${declared[@]}" <"$W/plan" || die "refusing: nothing was changed"
else
  note "no package of an earlier environment is installed"
fi
note "also: greetd becomes the display manager, os-release names Veyrune, and the rosemary-glacier"
note "APT source and the cutefish-compositor diversion are removed if present"
if [ -z "$apply" ]; then
  note "plan only: nothing was changed. Run again with --apply."
  exit 0
fi

note "saving a snapshot before the change"
: >"$W/paths"
snapshot=$("$INSTALLER/Snapshot.sh" "$artifacts" --paths "$W/paths") || die "no snapshot, so nothing was changed"

# The new display manager first, so that a failure below still boots into it.
phone 'ln -sfn /usr/lib/systemd/system/greetd.service /etc/systemd/system/display-manager.service &&
  systemctl daemon-reload && systemctl enable greetd.service veyrune-setup.socket &&
  systemctl set-default graphical.target' || die "cannot make greetd the display manager. Snapshot: $snapshot"
if [ -n "$names" ]; then
  phone "DEBIAN_FRONTEND=noninteractive apt-get purge -y $names" ||
    die "removal failed; do not reboot before reading the output. Snapshot: $snapshot"
fi
phone 'rm -f /etc/apt/sources.list.d/rosemary-glacier.list
  rm -rf /var/cache/rosemary-glacier
  if dpkg-divert --list /usr/bin/cutefish-compositor | grep -q .; then
    dpkg-divert --no-rename --remove /usr/bin/cutefish-compositor
    rm -f /usr/bin/cutefish-compositor /usr/bin/cutefish-compositor.upstream
  fi
  # As in an image: the system names itself and declares its Debian base.
  rm -f /etc/os-release
  printf "%s\n" "PRETTY_NAME=\"Veyrune 1.0 (Debian 13)\"" NAME=Veyrune ID=veyrune ID_LIKE=debian \
    VERSION_ID=1.0 VERSION_CODENAME=trixie >/etc/os-release
  systemctl daemon-reload' || die "cleanup failed. Snapshot: $snapshot"

audit=$(phone 'dpkg --audit')
[ -z "$audit" ] || die "dpkg reports problems: $audit"
note "files of the earlier keyboard and session switcher that no package owns, if any:"
phone 'find /usr/bin /usr/local /usr/sbin /etc/systemd /etc/xdg \( -name "rosemary-keyboard*" -o -name "rosemary-session*" \) 2>/dev/null |
  while IFS= read -r f; do dpkg -S "$f" >/dev/null 2>&1 || echo "$f"; done' >&2 || true
note "migrated. Snapshot: $snapshot. Reboot to start Veyrune."
