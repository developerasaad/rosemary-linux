#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Build the device support package into out/. Needs debhelper, and the patched
# kernel tree for the audio profile ("Build/fetch.sh sources").
. "$(dirname "$0")/../common.sh"
NAME=veyrune-device-$DEVICE_CODENAME
VERSION=1.0+$VERSION_STAMP
B=$TMP/build/$NAME
S=$B/source
rm -rf -- "${B:?}"
mkdir -p "$S/audio-ucm"
cp -a "$ROOT/Packaging/$NAME/debian" "$S/debian"
cp -a "$DEVICE_DIR/Configuration" "$S/configuration"
cp -a "$KSRC/tools/audio-ucm/." "$S/audio-ucm/"
cat > "$S/debian/changelog" <<EOF
$NAME ($VERSION) $DEBIAN_SUITE; urgency=medium

  * Built from this repository.

 -- Veyrune <root@localhost>  $(date -u -R -d "@$VERSION_STAMP")
EOF
(cd "$S" && dpkg-buildpackage -b -uc -us)
rm -f -- "$OUT/${NAME}"_*.deb
cp "$B/${NAME}_${VERSION}_all.deb" "$OUT/"
