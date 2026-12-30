#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# device.sh SOURCE_DIR: stage the source tree of the device support package. The
# audio profile comes from the patched kernel tree.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
S=${1:?source directory}
NAME=veyrune-device-$DEVICE_CODENAME
"$ROOT/Build/fetch.sh" sources
mkdir -p "$S/audio-ucm"
cp -a "$ROOT/Packaging/$NAME/debian" "$S/debian"
cp -a "$DEVICE_DIR/Configuration" "$S/configuration"
cp -a "$KSRC/tools/audio-ucm/." "$S/audio-ucm/"
mkdir -p "$S/configuration/etc/veyrune"
cat >"$S/configuration/etc/veyrune/phoc.ini" <<EOF
# Compositor configuration, generated from the device profile. The session
# starts phoc with this file.
[core]
xwayland=true

[output:$SYSTEM_PANEL]
scale = $SYSTEM_SCALE
EOF
cat > "$S/debian/changelog" <<EOF
$NAME (1.0+$VERSION_STAMP) $DEBIAN_SUITE; urgency=medium

  * Built from this repository.

 -- Veyrune <root@localhost>  $(date -u -R -d "@$VERSION_STAMP")
EOF
