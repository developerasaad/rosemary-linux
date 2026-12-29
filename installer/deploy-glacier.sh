#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Install the CI-built Glacier packages on a running phone over SSH. Nothing is
# flashed and the current desktop stays the one that boots.
# usage: installer/deploy-glacier.sh [--plan] [HOST]   (default: the USB address)
# --plan copies the packages and shows what APT would do, without installing.
# Get the packages first:  gh run download RUN_ID -n glacier -D out/glacier
set -eu
cd "$(dirname "$0")/.."
plan_only=
[ "${1:-}" != --plan ] || { plan_only=1; shift; }
host=${1:-172.16.42.1}
repo=out/glacier
dest=/var/cache/rosemary-glacier
phone() { ssh -i private/dev_ed25519 -o BatchMode=yes -o StrictHostKeyChecking=accept-new "root@$host" "$@"; }

[ -f "$repo/SHA256SUMS" ] || { echo "no packages in $repo" >&2; exit 1; }
(cd "$repo" && shasum -a 256 -c --quiet SHA256SUMS)
phone 'grep -q xiaomi,rosemary /proc/device-tree/compatible' || { echo "$host is not a rosemary" >&2; exit 1; }

phone "mkdir -p $dest"
# Replace the package set as a whole, so no stale package stays in the index.
tar -C "$repo" -cf - . | phone "cd $dest && rm -f -- *.deb && tar -xf - --no-same-owner"
phone "cd $dest && sha256sum -c --quiet SHA256SUMS"
phone "echo 'deb [trusted=yes] file:$dest ./' >/etc/apt/sources.list.d/rosemary-glacier.list && apt-get update -q"
# The list before the first install is what a rollback returns to.
phone "[ -f /var/lib/rosemary/packages.before-glacier ] ||
  { mkdir -p /var/lib/rosemary && dpkg-query -W -f '\${Package}\n' >/var/lib/rosemary/packages.before-glacier; }"

echo "== planned changes"
plan=$(phone "apt-get -s --no-install-recommends install rosemary-glacier")
printf '%s\n' "$plan" | grep -E '^(Remv|Inst)' | awk '{print $1}' | sort | uniq -c
echo "upgrades of installed packages:"
printf '%s\n' "$plan" | grep -E '^Inst [^ ]+ \[' | awk '{print "  "$2, $3}' || true
if printf '%s\n' "$plan" | grep -q '^Remv'; then
  printf '%s\n' "$plan" | grep '^Remv' >&2
  echo "refusing: the install would remove packages" >&2
  exit 1
fi
[ -z "$plan_only" ] || exit 0
phone "DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends install rosemary-glacier"
echo "installed. Try it with: ssh root@$host rosemary-session try glacier"
