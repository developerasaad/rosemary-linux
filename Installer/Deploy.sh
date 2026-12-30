#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Deploy.sh PACKAGES_DIR|RUN_ID [--boot] [--apply] [--remove PACKAGE]...
#
# Update an installed phone with the packages of a CI run over SSH. Without
# --apply it shows the file differences and the APT plan and changes nothing.
#   --boot     include the kernel package. Installing it writes the boot partition.
#   --apply    save a snapshot, then install.
#   --remove   declare a package that the plan may remove. Anything else that
#              APT would remove stops the deployment.
# The single-quoted commands are expanded by the shell on the phone.
# shellcheck disable=SC2016
# shellcheck source=Installer/common.sh
. "$(dirname "$0")/common.sh"
usage="usage: Deploy.sh PACKAGES_DIR|RUN_ID [--boot] [--apply] [--remove PACKAGE]..."
[ $# -ge 1 ] || die "$usage"
source=$1
shift
boot=
apply=
declared=()
while [ $# -gt 0 ]; do
  case $1 in
    --boot) boot=1 ;;
    --apply) apply=1 ;;
    --remove) [ $# -ge 2 ] || die "$usage"; declared+=(--declared "$2"); shift ;;
    *) die "$usage" ;;
  esac
  shift
done
artifacts=$(artifact_dir "$source" veyrune-packages)
load_device "$artifacts"
device_package=veyrune-device-$DEVICE_CODENAME
# The device package replaces the package the phone was first set up with.
declared+=(--declared "$DEVICE_CODENAME-device")

# Split the supplied packages: kernels need --boot.
names=()
kernel_names=()
files=()
kernel_files=()
listed "$artifacts" packages.manifest || die "$artifacts has no checksummed packages.manifest"
while IFS=$'\t' read -r name version _ file; do
  [[ $name =~ ^[a-z0-9][a-z0-9+.-]*$ && $file =~ ^[A-Za-z0-9][A-Za-z0-9._+~-]*\.deb$ ]] ||
    die "unexpected entry in packages.manifest: $name $file"
  listed "$artifacts" "$file" || die "$file is not covered by SHA256SUMS"
  case $name in
    linux-image-*)
      if [ -n "$boot" ]; then
        kernel_names+=("$name")
        kernel_files+=("$file")
      else
        note "left out: $name $version (a kernel; pass --boot to include it)"
      fi ;;
    *)
      names+=("$name")
      files+=("$file") ;;
  esac
done <"$artifacts/packages.manifest"
all_files=(${files[@]+"${files[@]}"} ${kernel_files[@]+"${kernel_files[@]}"})
[ ${#all_files[@]} -gt 0 ] || die "no package to install"
supplied=()
for name in ${names[@]+"${names[@]}"} ${kernel_names[@]+"${kernel_names[@]}"}; do
  supplied+=(--supplied "$name")
done

require_device
W=$(mktemp -d)
R=
cleanup() {
  [ -z "$R" ] || phone "rm -rf -- $R" || echo "warning: could not remove $R on the phone" >&2
  rm -rf -- "$W"
}
trap cleanup EXIT

note "copying ${#all_files[@]} package(s) to the phone"
R=$(phone 'mktemp -d /tmp/veyrune-deploy.XXXXXX')
[[ $R =~ ^/tmp/veyrune-deploy\.[A-Za-z0-9]+$ ]] || { R=; die "could not create a directory on the phone"; }
tar -C "$artifacts" --no-xattrs -cf - "${all_files[@]}" SHA256SUMS |
  phone "chmod 755 $R && tar -C $R -xf - --no-same-owner"
phone "cd $R && sha256sum --quiet --ignore-missing -c SHA256SUMS" || die "the copies on the phone are damaged"

# Files of the non-kernel packages, compared with what the phone holds. A first
# installation takes over files that were copied by hand.
: >"$W/paths"
boot_trigger=
for file in ${files[@]+"${files[@]}"}; do
  phone "dpkg-deb --fsys-tarfile $R/$file | tar -tf - | sed -n -e '/\/\$/d' -e 's|^\./|/|p'" >>"$W/paths"
  triggers=$(phone "dpkg-deb -I $R/$file triggers 2>/dev/null || true")
  grep -q 'update-initramfs' <<<"$triggers" && boot_trigger=1
  phone "dpkg-deb -x $R/$file $R/root"
done
note "files that exist on the phone and differ from the new packages"
phone "cd $R && mkdir -p root && while IFS= read -r p; do
    old=\$p new=root\$p
    [ -e \"\$old\" ] || [ -L \"\$old\" ] || continue
    if [ -L \"\$new\" ] || [ -L \"\$old\" ]; then
      [ \"\$(readlink \"\$old\")\" != \"\$(readlink \"\$new\")\" ] || continue
    else
      ! cmp -s \"\$old\" \"\$new\" || continue
    fi
    owner=\$(dpkg -S \"\$p\" 2>/dev/null | cut -d: -f1)
    echo \"--- \$p (\${owner:-owned by no package})\"
    diff -u \"\$old\" \"\$new\" || true
  done" <"$W/paths" | tee "$W/diff"
[ -s "$W/diff" ] || note "none"

# plan FILES...: simulate the installation, show it and apply the guards.
plan() {
  local args="" file
  for file in "$@"; do args="$args ./$file"; done
  phone "cd $R && LC_ALL=C apt-get -s install --no-install-recommends$args" >"$W/plan" || die "APT cannot plan the installation"
  cat "$W/plan"
  guard removals "${declared[@]}" <"$W/plan" || die "refusing: nothing was installed by this step"
}
note "APT plan"
plan "${all_files[@]}"
if [ -z "$boot" ]; then
  guard boot "${supplied[@]}" <"$W/plan" || die "refusing: this needs --boot"
  [ -z "$boot_trigger" ] || die "refusing: a package rebuilds the boot image; this needs --boot"
fi
if [ -z "$apply" ]; then
  note "plan only: nothing was installed. Run again with --apply."
  exit 0
fi

if [ -n "$boot" ]; then
  cat >&2 <<EOF
This can write partition $BOOT_PARTITION of $DEVICE_CODENAME at $PHONE to start the new kernel.
There is no previous-kernel fallback: if the phone does not boot, flash the
snapshot's boot partition image from Fastboot (see its RESTORE.txt).
EOF
fi
note "saving a snapshot before the change"
snapshot=$("$INSTALLER/Snapshot.sh" "$artifacts" --paths "$W/paths") || die "no snapshot, so nothing was installed"
before=$(phone "sha256sum /dev/disk/by-partlabel/$BOOT_PARTITION")

# install FILES...: taking over hand-copied files means taking the package's
# version (the snapshot has the old ones); upgrades keep local changes.
install_packages() {
  local args="" file conf=--force-confold options=--no-remove installed
  for file in "$@"; do args="$args ./$file"; done
  plan "$@"
  installed=$(phone "dpkg-query -W -f '\${db:Status-Abbrev}' $device_package 2>/dev/null || true")
  [[ $installed == ii* ]] || conf=--force-confnew
  # If the plan removes nothing, APT must not remove anything either.
  ! grep -Eq '^(Remv|Purg) ' "$W/plan" || options=
  phone "cd $R && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends $options -o Dpkg::Options::=$conf$args" ||
    die "installation failed; do not reboot before reading the output. Snapshot: $snapshot"
}
# The device package first: its boot scripts and command line build the image.
if [ ${#files[@]} -gt 0 ]; then
  note "installing ${names[*]}"
  install_packages "${files[@]}"
fi
if [ ${#kernel_files[@]} -gt 0 ]; then
  note "installing ${kernel_names[*]}"
  install_packages "${kernel_files[@]}"
fi

audit=$(phone 'dpkg --audit')
[ -z "$audit" ] || die "dpkg reports problems: $audit"
after=$(phone "sha256sum /dev/disk/by-partlabel/$BOOT_PARTITION")
if [ "$before" != "$after" ]; then
  [ -n "$boot" ] || die "$BOOT_PARTITION changed without --boot; restore it from $snapshot"
  phone "f=/boot/$DEVICE_CODENAME-boot.img; cmp -n \$(stat -c %s \$f) \$f /dev/disk/by-partlabel/$BOOT_PARTITION" ||
    die "$BOOT_PARTITION does not hold the new boot image. Do not reboot. Snapshot: $snapshot"
  note "$BOOT_PARTITION was written and verified"
else
  note "$BOOT_PARTITION is unchanged"
fi
note "installed. Snapshot: $snapshot. Nothing was rebooted."
