#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Provision.sh IMAGE_DIR|RUN_ID
#   A new installation: send the SSH public key over USB, copy the firmware and
#   factory records named by Firmware.list and the account, check them and reboot.
# Provision.sh --key-only
#   Send the key only, to get SSH on the test boot system.
#
# Private inputs, all in private/: dev_ed25519 and dev_ed25519.pub, firmware/device/,
# firmware/vendor/ and optionally account (one line, name:password-hash, with the
# hash from `openssl passwd -6`).
# The single-quoted commands are expanded by the shell on the phone.
# shellcheck disable=SC2016
# shellcheck source=Installer/common.sh
. "$(dirname "$0")/common.sh"
[ $# -eq 1 ] || die "usage: Provision.sh IMAGE_DIR|RUN_ID, or Provision.sh --key-only"
for file in "$KEY" "$KEY.pub"; do
  [ -f "$file" ] || die "missing $file (ssh-keygen -t ed25519 -f $KEY)"
done
W=$(mktemp -d)
trap 'rm -rf -- "$W"' EXIT

# send_key: 0 if the device took the key, 2 if nothing is listening.
send_key() {
  local status=0 attempt
  # A new installation needs a while to boot and open the socket.
  for attempt in 1 2 3 4 5 6 7 8 9 10 11 12; do
    status=0
    python3 -B "$INSTALLER/send-key.py" "$PHONE" 2222 <"$KEY.pub" || status=$?
    [ "$status" = 2 ] || break
    [ "$attempt" = 12 ] || sleep 5
  done
  return "$status"
}

if [ "$1" = --key-only ]; then
  send_key || die "the key was not accepted; is the test boot system running and connected over USB?"
  # The test boot system makes new host keys on every boot.
  note "key accepted. Connect with:"
  echo "ssh -i $KEY -o UserKnownHostsFile=/dev/null -o StrictHostKeyChecking=no root@$PHONE"
  exit 0
fi

artifacts=$(artifact_dir "$1" veyrune-image)
load_device "$artifacts"
listed "$artifacts" Firmware.list || die "$artifacts has no checksummed Firmware.list"

# Everything local is checked before the device is touched.
missing=0
: >"$W/list"
: >"$W/device"
: >"$W/vendor"
: >"$W/sums"
while IFS= read -r file; do
  case $file in '' | '#'*) continue ;; esac
  [[ $file =~ ^[A-Za-z0-9][A-Za-z0-9._/-]*$ && $file != *..* ]] || die "bad firmware name '$file'"
  from=
  for directory in device vendor; do
    [ ! -f "$PRIVATE/firmware/$directory/$file" ] || { from=$directory; break; }
  done
  if [ -z "$from" ]; then
    echo "missing: $PRIVATE/firmware/{device,vendor}/$file" >&2
    missing=$((missing + 1))
    continue
  fi
  echo "$file" >>"$W/list"
  echo "$file" >>"$W/$from"
  sum=$(shasum -a 256 "$PRIVATE/firmware/$from/$file")
  echo "${sum%% *}  $file" >>"$W/sums"
done <"$artifacts/Firmware.list"
[ "$missing" = 0 ] || die "$missing firmware file(s) missing; nothing was changed"
user=
hash=
if [ -f "$PRIVATE/account" ]; then
  IFS=: read -r user hash <"$PRIVATE/account" || true
  [[ $user =~ ^[a-z][a-z0-9_-]*$ && $hash =~ ^\$[A-Za-z0-9./\$=,]+$ ]] ||
    die "$PRIVATE/account must be one line, name:password-hash"
fi

if phone true 2>/dev/null; then
  note "SSH already works; not sending the key"
else
  note "sending the public key to $PHONE over USB"
  send_key || die "the key was not accepted; is the new installation running and connected over USB?"
  # A device that took a key is a new installation, so its host key is new.
  [ ! -f "$KNOWN_HOSTS" ] || ssh-keygen -q -R "$PHONE" -f "$KNOWN_HOSTS" >/dev/null 2>&1
fi
require_device

note "copying $(($(wc -l <"$W/list"))) firmware files and factory records"
for directory in device vendor; do
  [ -s "$W/$directory" ] || continue
  tar -C "$PRIVATE/firmware/$directory" --no-xattrs -cf - -T "$W/$directory" |
    phone 'tar -C /usr/lib/firmware -xf - --no-same-owner'
done
phone 'cd /usr/lib/firmware && xargs -r chmod 644 --' <"$W/list"

if [ -n "$user" ]; then
  note "creating the account $user"
  printf '%s:%s\n' "$user" "$hash" | phone 'IFS=: read -r user hash &&
    { id "$user" >/dev/null 2>&1 || useradd -m -s /bin/bash -G sudo,audio,video "$user"; } &&
    printf "%s:%s\n" "$user" "$hash" | chpasswd -e'
else
  note "no $PRIVATE/account: no user account is created"
fi

note "checking the files on the device"
phone 'cd /usr/lib/firmware && while IFS= read -r f; do
    if [ -f "$f" ]; then sha256sum "$f"; else echo "missing  $f"; fi
  done' <"$W/list" >"$W/device-sums"
bad=$(awk 'NR == FNR {want[$2] = $1; next} {got[$2] = $1}
  END {for (f in want) if (got[f] != want[f]) print (got[f] == "missing" || got[f] == "" ? "missing: " : "differs: ") f}' \
  "$W/sums" "$W/device-sums")
[ -z "$bad" ] || { echo "$bad" >&2; die "the device does not hold all firmware; not rebooting"; }

note "provisioned; rebooting"
phone 'systemctl reboot'
