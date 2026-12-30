#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# vetrio.sh SOURCE_DIR: stage the source tree of veyrune-vetrio from the pinned
# Vetrio release. The icon files are copied unchanged.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
# shellcheck source=Resources/Icons/Vetrio.lock
. "$ROOT/Resources/Icons/Vetrio.lock"
S=${1:?source directory}
NAME=veyrune-vetrio

downloads=$TMP/src/vetrio
mkdir -p "$downloads"
if [ ! -f "$downloads/$VETRIO_ARCHIVE" ]; then
  curl -fsSL --retry 5 -o "$downloads/$VETRIO_ARCHIVE.part" "$VETRIO_URL"
  mv "$downloads/$VETRIO_ARCHIVE.part" "$downloads/$VETRIO_ARCHIVE"
fi
(cd "$downloads" && sha256sum -c --quiet <<<"$VETRIO_SHA256  $VETRIO_ARCHIVE")

mkdir -p "$S"
cp -a "$ROOT/Packaging/$NAME/debian" "$S/debian"
python3 -B "$ROOT/Build/Packages/vetrio.py" "$downloads/$VETRIO_ARCHIVE" "$S/assets" "$VETRIO_VERSION"

# Written here, from the release's own texts, so that the repository holds no copy.
{
  cat <<EOF
Icon files of Vetrio $VETRIO_VERSION, unchanged, a subset of the release
$VETRIO_URL
(SHA-256 $VETRIO_SHA256).
index.tsv is a reduced form of Vetrio's catalogue and compatibility map.
Vetrio is not covered by the licence of Veyrune. Its notice and licence follow;
its other notices are in /usr/share/$NAME.

EOF
  cat "$S/assets/NOTICE"
  echo
  cat "$S/assets/LICENSE"
} >"$S/debian/copyright"
cat >"$S/debian/changelog" <<EOF
$NAME ($VETRIO_VERSION+$VERSION_STAMP) $DEBIAN_SUITE; urgency=medium

  * Built from this repository.

 -- Veyrune <root@localhost>  $(date -u -R -d "@$VERSION_STAMP")
EOF
