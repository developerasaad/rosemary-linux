# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# shellcheck shell=bash
# Debian build roots from the pinned snapshot, sourced after common.sh. Every
# build runs in a throw-away overlay of one clean base root, so only its declared
# build dependencies are present. Needs mmdebstrap and a native arm64 host.
PKG_BUILD=$TMP/build/packages
BASE=$PKG_BUILD/base
SNAPSHOT=http://snapshot.debian.org/archive

make_base() {
  [ ! -f "$PKG_BUILD/.base-complete" ] || return 0
  [ "$(uname -m)" = aarch64 ] || { echo "building packages needs a native arm64 host" >&2; return 1; }
  [ ! -e "$BASE" ] || { echo "$BASE is incomplete; remove it and run again" >&2; return 1; }
  mkdir -p "$PKG_BUILD"
  # A snapshot's release files expire, and the service throttles downloads.
  sudo TMPDIR="$TMPDIR" mmdebstrap "${MMOPTS[@]}" --mode=root --architectures=arm64 --variant=buildd \
    --aptopt='Acquire::Check-Valid-Until "false"' --aptopt='Acquire::Retries "5"' \
    "$DEBIAN_SUITE" "$BASE" \
    "deb $SNAPSHOT/debian/$DEBIAN_SNAPSHOT $DEBIAN_SUITE main" \
    "deb $SNAPSHOT/debian/$DEBIAN_SNAPSHOT $DEBIAN_SUITE-updates main" \
    "deb $SNAPSHOT/debian-security/$DEBIAN_SNAPSHOT $DEBIAN_SUITE-security main"
  printf 'Acquire::Check-Valid-Until "false";\nAcquire::Retries "5";\n' |
    sudo tee "$BASE/etc/apt/apt.conf.d/99snapshot" >/dev/null
  sudo mkdir -p "$BASE/build"
  touch "$PKG_BUILD/.base-complete"
}

# in_overlay DIR COMMAND: run COMMAND in a fresh overlay of the base root with
# DIR/build mounted on /build. The mounts vanish with the private namespace.
in_overlay() {
  local d=$1
  shift
  sudo mkdir -p "$d/upper" "$d/work" "$d/root" "$d/build"
  # shellcheck disable=SC2016 # the inner script expands its own arguments
  sudo unshare --mount --propagation private sh -ec '
    d=$1 base=$2 cmd=$3
    mount -t overlay overlay -o "lowerdir=$base,upperdir=$d/upper,workdir=$d/work" "$d/root"
    mount -t proc proc "$d/root/proc"
    mount --rbind /dev "$d/root/dev"
    mount --bind "$d/build" "$d/root/build"
    cp /etc/resolv.conf "$d/root/etc/resolv.conf"
    exec chroot "$d/root" env -i HOME=/root PATH=/usr/sbin:/usr/bin:/sbin:/bin \
      LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive bash -euo pipefail -c "$cmd"
  ' sh "$d" "$BASE" "$*"
}

discard() { sudo rm -rf --one-file-system -- "${1:?}"; }
