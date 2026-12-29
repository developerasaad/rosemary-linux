#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Build the Glacier stack as Debian arm64 packages. Runs natively on an arm64
# Linux host (the CI runner). Output:
#   out/glacier/          packages, apt index, checksums and source manifest
#   out/glacier-dbgsym/   debug symbol packages
# Each package is built in a throw-away overlay of a clean Debian build root, so
# only its declared build dependencies are present. Packages whose inputs did not
# change are taken from .temporary/cache/glacier.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
[ "$(uname -m)" = aarch64 ] || { echo "glacier.sh needs a native arm64 host" >&2; exit 1; }

P=$ROOT/packages/glacier
CACHE=$TMP/cache/glacier
SRC=$TMP/src/glacier
B=$TMP/build/glacier
BASE=$B/base
REPO=$B/repo
mkdir -p "$CACHE" "$SRC" "$B" "$REPO"
rm -rf -- "${OUT:?}/glacier" "${OUT:?}/glacier-dbgsym"
mkdir -p "$OUT/glacier" "$OUT/glacier-dbgsym"
rm -f -- "$REPO"/*.deb
: > "$REPO/Packages"

if [ ! -f "$B/.base-complete" ]; then
  [ ! -e "$BASE" ] || { echo "$BASE is incomplete; remove it and run again" >&2; exit 1; }
  sudo TMPDIR="$TMPDIR" mmdebstrap "${MMOPTS[@]}" --mode=root --architectures=arm64 --variant=buildd \
    --include=debhelper,apt-utils \
    "$DEBIAN_SUITE" "$BASE" \
    "deb $DEBIAN_MIRROR $DEBIAN_SUITE main" \
    "deb $DEBIAN_MIRROR $DEBIAN_SUITE-updates main" \
    "deb http://security.debian.org/debian-security $DEBIAN_SUITE-security main"
  echo 'deb [trusted=yes] file:/repo ./' | sudo tee "$BASE/etc/apt/sources.list.d/local.list" >/dev/null
  sudo mkdir -p "$BASE/repo" "$BASE/build"
  touch "$B/.base-complete"
fi

# in_overlay DIR COMMAND: run COMMAND in a fresh overlay of the base root with
# DIR/build mounted on /build. The mounts vanish with the private namespace.
in_overlay() {
  local d=$1
  shift
  sudo mkdir -p "$d/upper" "$d/work" "$d/root" "$d/build"
  sudo unshare --mount --propagation private sh -ec '
    d=$1 base=$2 repo=$3 cmd=$4
    mount -t overlay overlay -o "lowerdir=$base,upperdir=$d/upper,workdir=$d/work" "$d/root"
    mount -t proc proc "$d/root/proc"
    mount --rbind /dev "$d/root/dev"
    mount --bind "$repo" "$d/root/repo"
    mount --bind "$d/build" "$d/root/build"
    cp /etc/resolv.conf "$d/root/etc/resolv.conf"
    exec chroot "$d/root" env -i HOME=/root PATH=/usr/sbin:/usr/bin:/sbin:/bin \
      LANG=C.UTF-8 DEBIAN_FRONTEND=noninteractive bash -euo pipefail -c "$cmd"
  ' sh "$d" "$BASE" "$REPO" "$*"
}
discard() { sudo rm -rf --one-file-system -- "${1:?}"; }

# Everything outside the sources that changes the binaries: the toolchain and Qt,
# whose private API several packages use.
discard "$B/probe"
in_overlay "$B/probe" 'apt-get -qq update >/dev/null
  apt-cache policy gcc g++ libc6-dev debhelper qt6-base-private-dev qt6-declarative-private-dev \
    qt6-wayland-private-dev | grep -E "^[a-z]|Candidate" > /build/sysroot'
SYSROOT_ID=$(sha256sum < "$B/probe/build/sysroot" | cut -c1-16)
cp "$B/probe/build/sysroot" "$OUT/glacier/SYSROOT"
discard "$B/probe"

# Binary package name -> packaging directory, for dependency ordering and cache keys.
# A rebuilt package gets the time of the commit that rebuilt it, so that APT
# upgrades it. Cached packages keep the version they were built with.
BUILD_STAMP=$(git -C "$ROOT" log -1 --format=%ct)
declare -A PROVIDER=() KEY=() FAILED=()
while read -r name _; do
  PROVIDER[$name]=$name
  PROVIDER[$name-dev]=$name
  if [ -f "$P/$name/control" ]; then
    while read -r bin; do PROVIDER[$bin]=$name; done < <(sed -n 's/^Package: *//p' "$P/$name/control")
  fi
done < <(grep -v '^#' "$P/sources")

fetch() { # name url commit
  local d=$SRC/$1
  if [ "$(git -C "$d" rev-parse HEAD 2>/dev/null)" != "$3" ]; then
    rm -rf -- "${d:?}"
    git init -q "$d"
    git -C "$d" remote add origin "$2"
    git -C "$d" fetch -q --depth 1 origin "$3"
    git -C "$d" checkout -q FETCH_HEAD
    git -C "$d" submodule update -q --init --recursive --depth 1
  fi
}

prepare() { # name url commit version license upstream
  local name=$1 url=$2 commit=$3 version=$4 license=${5//_/ } upstream=$6 w=$B/pkg/$1
  discard "$w"
  mkdir -p "$w/build"
  local s=$w/build/src date
  if [ "$url" = local ]; then
    mkdir -p "$s"
    cp -a "$P/$name/root" "$s/"
    date=$(git -C "$ROOT" log -1 --format=%cD -- "$P/$name")
  else
    fetch "$name" "$url" "$commit"
    cp -a "$SRC/$name" "$s"
    date=$(git -C "$s" log -1 --format=%cD)
    find "$s" -name .git -prune -exec rm -rf -- {} +
  fi
  if [ -d "$P/$name/patches" ]; then
    for f in "$P/$name"/patches/*.patch; do patch -s -d "$s" -p1 --no-backup-if-mismatch < "$f"; done
  fi
  if [ "$upstream" != upstream ]; then
    rm -rf -- "$s/debian"
    mkdir -p "$s/debian/source"
    cp "$P/$name/control" "$P/$name/rules" "$P/common.mk" "$P/split.sh" "$s/debian/"
    local extra
    for extra in install.sh postinst dsme.service.in; do
      if [ -f "$P/$name/$extra" ]; then cp "$P/$name/$extra" "$s/debian/"; fi
    done
    echo '3.0 (native)' > "$s/debian/source/format"
    [ "$url" = local ] || cat > "$s/debian/copyright" <<EOF
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Source: $url
Comment: Built from commit $commit. Upstream's licence files are installed
 in the upstream/ directory next to this file.

Files: *
Copyright: the authors named in the upstream source
License: $license
EOF
  fi
  local source
  source=$(sed -n 's/^Source: *//p' "$s/debian/control")
  cat > "$s/debian/changelog" <<EOF
$source ($version+rosemary$BUILD_STAMP) $DEBIAN_SUITE; urgency=medium

  * Built for rosemary from ${commit/#-/this repository}.

 -- rosemary-linux <root@localhost>  $date
EOF
}

build_one() { # name
  local name=$1 w=$B/pkg/$1
  in_overlay "$w" "apt-get -qq update
    cd /build/src
    apt-get -y --no-install-recommends build-dep ./ >/build/deps.log || { cat /build/deps.log; exit 1; }
    DEB_BUILD_OPTIONS='parallel=$(nproc) nocheck' dpkg-buildpackage -b -uc -us"
}

index() {
  in_overlay "$B/index" 'cd /repo && apt-ftparchive packages . > Packages'
  discard "$B/index"
}

while IFS=$'\t' read -r name url commit version license upstream; do
  case $name in '#'* | '') continue ;; esac
  # Key: this line, the packaging, the build environment and local dependencies.
  deps=""
  if [ -f "$P/$name/control" ]; then
    deps=$(sed -n 's/^Build-Depends: *//p' "$P/$name/control" | tr ',|' '\n' | awk '{print $1}')
  elif [ "$name" = libdbusaccess ]; then
    deps=libglibutil-dev
  fi
  depkeys=""
  skip=""
  for d in $deps; do
    p=${PROVIDER[$d]:-}
    [ -n "$p" ] && [ "$p" != "$name" ] || continue
    [ -z "${FAILED[$p]:-}" ] || skip=$p
    [ -n "${KEY[$p]:-}${FAILED[$p]:-}" ] || { echo "$name: $d is listed after it in sources" >&2; exit 1; }
    depkeys+=" ${KEY[$p]:-}"
  done
  if [ -n "$skip" ]; then
    echo "== $name: skipped, $skip failed"
    FAILED[$name]=1
    continue
  fi
  key=$({
    echo "$url $commit $version $license $upstream $SYSROOT_ID $depkeys"
    cat "$P/common.mk" "$P/split.sh"
    [ ! -d "$P/$name" ] || (cd "$P/$name" && find . -type f | LC_ALL=C sort | xargs sha256sum &&
      find . -type l -printf '%p %l\n' | LC_ALL=C sort)
  } | sha256sum | cut -c1-24)
  KEY[$name]=$key
  c=$CACHE/$name-$key
  if [ ! -f "$c/.complete" ]; then
    echo "::group::build $name $version"
    ok=1
    prepare "$name" "$url" "$commit" "$version" "$license" "${upstream:-}"
    build_one "$name" || ok=""
    echo "::endgroup::"
    if [ -z "$ok" ]; then
      echo "::error::$name failed to build"
      FAILED[$name]=1
      unset "KEY[$name]"
      discard "$B/pkg/$name"
      continue
    fi
    rm -rf -- "${c:?}"
    mkdir -p "$c"
    cp "$B/pkg/$name"/build/*.deb "$c/"
    touch "$c/.complete"
    discard "$B/pkg/$name"
  else
    echo "== $name $version: cached"
  fi
  cp "$c"/*.deb "$REPO/"
  index
done < "$P/sources"

[ "${#FAILED[@]}" -eq 0 ] || { echo "failed or skipped: ${!FAILED[*]}" >&2; exit 1; }

# Drop cache entries that no longer match any package.
for c in "$CACHE"/*; do
  n=${c##*/}
  n=${n%-*}
  [ "$c" = "$CACHE/$n-${KEY[$n]:-}" ] || rm -rf -- "$c"
done

for f in "$REPO"/*.deb; do
  case ${f##*/} in
    *-dbgsym_*) cp "$f" "$OUT/glacier-dbgsym/" ;;
    *) cp "$f" "$OUT/glacier/" ;;
  esac
done

# The set must install together on a clean Debian system, and every QML module
# the shell and applications import must then exist.
runtime=$(cd "$OUT/glacier" && printf '%s\n' *.deb | cut -d_ -f1 | grep -vE -- '(-dev|-headers)$' | tr '\n' ' ')
discard "$B/check"
sudo mkdir -p "$B/check/build"
sudo cp "$ROOT/Build/check-qml.py" "$B/check/build/"
in_overlay "$B/check" "apt-get -qq update
  apt-get -y --no-install-recommends install $runtime >/build/install.log || { tail -50 /build/install.log; exit 1; }
  apt-get -y --no-install-recommends install python3 >/dev/null
  python3 /build/check-qml.py $runtime"
discard "$B/check"

(
  cd "$OUT/glacier"
  in=$(grep -v '^#' "$P/sources" | cut -f1-5)
  printf 'name\turl\tcommit\tversion\tlicense\n%s\n' "$in" > SOURCES
  cp "$REPO/Packages" Packages.all
  awk -v RS= -v ORS='\n\n' '!/Package: [^\n]*-dbgsym/' Packages.all > Packages
  rm Packages.all
  sha256sum -- *.deb Packages SOURCES SYSROOT > SHA256SUMS
  du -ch -- *.deb | tail -n1
)
