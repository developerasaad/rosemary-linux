#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Build the local Debian packages into out/:
#   rosemary-keyboard    floating PC keyboard (arm64)
#   cutefish-compositor  upstream compositor plus the touch keyboard patch (arm64)
# They are compiled in a Debian arm64 build root.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/common.sh"
# shellcheck source=packages/cutefish.lock
. "$ROOT/packages/cutefish.lock"
KEYBOARD_VERSION=1.0
CSRC=$TMP/src/cutefish-compositor
PSRC=$TMP/src/cutefish-packaging
B=$TMP/build/debroot

# The package build reads the pinned commit only, so local edits in the checkout
# do not matter.
checkout() {
  [ -d "$1/.git" ] || git clone -q --no-checkout "$2" "$1"
  if [ "$(git -C "$1" rev-parse HEAD)" != "$3" ] || [ -z "$(ls "$1")" ]; then
    git -C "$1" checkout -q "$3"
  fi
}
checkout "$CSRC" "$CUTEFISH_COMPOSITOR_URL" "$CUTEFISH_COMPOSITOR_COMMIT"
checkout "$PSRC" "$CUTEFISH_PACKAGING_URL" "$CUTEFISH_PACKAGING_COMMIT"

# --- arm64 build root --------------------------------------------------------
if [ ! -f "$B/.complete" ]; then
  [ ! -e "$B" ] || { echo "$B is incomplete; remove it and run again" >&2; exit 1; }
  deps=$(sed -n '/^Build-Depends:/,/^Standards-Version:/p' "$PSRC/debian/cutefish-compositor/debian/control" |
    sed '$d; s/^Build-Depends://; s/([^)]*)//g' | tr -d ' \n' | sed 's/,$//')
  sudo TMPDIR="$TMPDIR" mmdebstrap "${MMOPTS[@]}" --mode=root --architectures=arm64 --variant=buildd \
    --include="$deps,libgtk-3-dev,libgtk-layer-shell-dev" \
    "$DEBIAN_SUITE" "$B" \
    "deb $DEBIAN_MIRROR $DEBIAN_SUITE main" \
    "deb $DEBIAN_MIRROR $DEBIAN_SUITE-updates main" \
    "deb http://security.debian.org/debian-security $DEBIAN_SUITE-security main" \
    "deb [signed-by=$ROOT/device/desktop/etc/apt/keyrings/cutefish.asc] $CUTEFISH_REPO"
  sudo touch "$B/.complete"
fi

W=$(sudo mktemp -d -p "$B/var/tmp" build.XXXXXX)
sudo chown "$(id -u):$(id -g)" "$W"
in_root() {
  # The mounts live in a private namespace and disappear with it.
  sudo unshare --mount sh -c 'mount -t proc proc "$1/proc" && mount --rbind /dev "$1/dev" &&
    exec chroot "$1" sh -ec "$2"' sh "$B" "$1"
}

# --- cutefish-compositor -----------------------------------------------------
mkdir "$W/compositor"
git -C "$CSRC" archive "$CUTEFISH_COMPOSITOR_COMMIT" | tar -x -C "$W/compositor"
patch -s -d "$W/compositor" -p1 < "$ROOT/packages/cutefish-compositor/touch-keyboard.patch"
cp -r "$PSRC/debian/cutefish-compositor/debian" "$W/compositor/"
echo '3.0 (native)' > "$W/compositor/debian/source/format"
cat - "$PSRC/debian/cutefish-compositor/debian/changelog" > "$W/compositor/debian/changelog" <<EOF
cutefish-compositor ($CUTEFISH_COMPOSITOR_VERSION) trixie; urgency=medium

  * Add a touch keyboard on the login and lock screens and a minimal
    wlr-layer-shell for rosemary-keyboard.

 -- rosemary-linux <root@localhost>  $(date -R -d "@$(git -C "$CSRC" log -1 --format=%ct "$CUTEFISH_COMPOSITOR_COMMIT")")

EOF
in_root "cd /var/tmp/${W##*/}/compositor && DEB_BUILD_OPTIONS='parallel=$(nproc) noddebs' dpkg-buildpackage -b -uc -us"
cp "$W"/cutefish-compositor_*_arm64.deb "$OUT/"

# --- rosemary-keyboard -------------------------------------------------------
K=$W/keyboard
install -Dm644 "$ROOT/packages/rosemary-keyboard/rosemary-keyboard.desktop" \
  "$K/usr/share/applications/rosemary-keyboard.desktop"
install -Dm644 "$ROOT/packages/rosemary-keyboard/70-rosemary-uinput.rules" \
  "$K/usr/lib/udev/rules.d/70-rosemary-uinput.rules"
mkdir -p "$K/usr/bin" "$K/DEBIAN"
cp "$ROOT/packages/rosemary-keyboard/rosemary-keyboard.c" "$W/"
in_root "cd /var/tmp/${W##*/} && gcc -O2 -Wall -Wextra -s -o keyboard/usr/bin/rosemary-keyboard rosemary-keyboard.c \$(pkg-config --cflags --libs gtk+-3.0 gtk-layer-shell-0)"
cat > "$K/DEBIAN/control" <<EOF
Package: rosemary-keyboard
Version: $KEYBOARD_VERSION
Architecture: arm64
Maintainer: rosemary-linux <root@localhost>
Depends: libc6, libgtk-3-0t64, libgtk-layer-shell0, udev
Section: x11
Priority: optional
Description: Floating PC keyboard for touch screens
 Creates a uinput keyboard, so it behaves like a physical one.
EOF
dpkg-deb --root-owner-group --build "$K" "$OUT/rosemary-keyboard_${KEYBOARD_VERSION}_arm64.deb" >/dev/null
sudo rm -rf -- "$W"
ls -l "$OUT"/*.deb
