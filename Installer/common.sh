# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# shellcheck shell=bash
# Shared by the Installer scripts. They run on macOS with its bash 3.2 and BSD
# tools, and need gh, ssh, python3, shasum and, for Flash.sh, fastboot.
#
# VEYRUNE_PHONE    address of the phone (default: the USB link, 172.16.42.1)
# VEYRUNE_PRIVATE  private inputs (default: private/ in the repository)
# shellcheck disable=SC2034 # the variables are used by the sourcing scripts
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
INSTALLER=$ROOT/Installer
PRIVATE=${VEYRUNE_PRIVATE:-$ROOT/private}
PHONE=${VEYRUNE_PHONE:-172.16.42.1}
KEY=$PRIVATE/dev_ed25519
KNOWN_HOSTS=$PRIVATE/known_hosts
# No ._ files in archives made on macOS.
export COPYFILE_DISABLE=1

die() { echo "error: $*" >&2; exit 1; }
note() { echo "== $*" >&2; }

guard() { python3 -B "$INSTALLER/guards.py" "$@"; }

# phone COMMAND: run a shell command on the phone as root.
phone() {
  ssh -i "$KEY" -o "UserKnownHostsFile=\"$KNOWN_HOSTS\"" -o StrictHostKeyChecking=accept-new \
    -o BatchMode=yes -o ConnectTimeout=10 "root@$PHONE" "$@"
}

# artifact_dir DIRECTORY|RUN_ID NAME: print a directory holding the CI artifact
# NAME with its checksums verified, downloading it for a run number.
artifact_dir() {
  local directory=$1
  if [[ $1 =~ ^[0-9]+$ ]] && [ ! -d "$1" ]; then
    directory=$ROOT/out/run-$1/$2
    [ -f "$directory/SHA256SUMS" ] || gh run download "$1" -n "$2" -D "$directory" >&2
  fi
  [ -f "$directory/SHA256SUMS" ] || die "$directory has no SHA256SUMS"
  (cd "$directory" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "checksums do not match in $directory"
  (cd "$directory" && pwd)
}

# listed DIRECTORY FILE: FILE is covered by the directory's checksums.
listed() {
  awk -v f="$2" '$2 == f || $2 == "*" f {n++} END {exit n != 1}' "$1/SHA256SUMS"
}

# load_device DIRECTORY: the device profile that CI resolved, from a verified
# artifact or snapshot directory.
load_device() {
  listed "$1" device.env || die "$1 has no checksummed device.env"
  # shellcheck disable=SC1091
  . "$1/device.env"
  : "${DEVICE_CODENAME:?}" "${DEVICE_COMPATIBLE:?}" "${BOOT_PARTITION:?}" \
    "${BOOT_FASTBOOT_PRODUCT:?}" "${BOOT_SLOT:?}" "${BOOT_WRITABLE:?}"
  # shellcheck disable=SC2086 # the list is split into arguments
  guard partition "$BOOT_PARTITION" $BOOT_WRITABLE || die "bad device profile in $1"
}

# require_device: the phone answers and is the device the artifacts are for.
require_device() {
  [ -f "$KEY" ] || die "missing $KEY"
  phone true || die "no SSH access to $PHONE"
  local compatible
  compatible=$(phone 'tr "\0" "\n" </proc/device-tree/compatible')
  grep -qxF "$DEVICE_COMPATIBLE" <<<"$compatible" || die "$PHONE is not a $DEVICE_COMPATIBLE"
}
