#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Build the local Debian packages into out/:
#   rosemary-device      device support files and audio profile (all)
#   rosemary-keyboard    floating PC keyboard (arm64)
#   cutefish-compositor  upstream compositor plus the touch keyboard patch (arm64)
# The arm64 packages are compiled in a Debian arm64 build root through qemu-user.
. "$(dirname "$0")/common.sh"
. "$ROOT/packages/cutefish.lock"
DEVICE_VERSION=1.0
KEYBOARD_VERSION=1.0
CSRC=$TMP/src/cutefish-compositor
PSRC=$TMP/src/cutefish-packaging
B=$TMP/build/debroot

# --- rosemary-device ---------------------------------------------------------
D=$(mktemp -d -p "$TMP/tmp" device.XXXXXX)
chmod 755 "$D"
cp -r "$DEVICE_DIR/Configuration/." "$D/"
# base-files owns these; the image build copies them instead.
rm "$D/etc/fstab" "$D/etc/hostname" "$D/etc/hosts"
mkdir -p "$D/usr/share/alsa/ucm2" "$D/DEBIAN"
cp -r "$KSRC/tools/audio-ucm/." "$D/usr/share/alsa/ucm2/"
cat > "$D/DEBIAN/control" <<EOF
Package: rosemary-device
Version: $DEVICE_VERSION
Architecture: all
Maintainer: rosemary-linux <root@localhost>
Depends: alsa-ucm-conf, initramfs-tools, mkbootimg, network-manager, systemd, udev
Section: admin
Priority: optional
Description: Redmi Note 10S (rosemary) device support
 Boot image update, USB network gadget, Wi-Fi start, power key policy and the
 ALSA use-case profile.
EOF
(cd "$D" && find etc -type f | sed 's|^|/|') > "$D/DEBIAN/conffiles"
dpkg-deb --root-owner-group --build "$D" "$OUT/rosemary-device_${DEVICE_VERSION}_all.deb" >/dev/null
rm -rf -- "$D"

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
