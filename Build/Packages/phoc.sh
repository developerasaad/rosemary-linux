#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# phoc.sh SOURCE_DIR: stage Debian's phoc source with the project's patches,
# the APT pin that keeps the patched build and the Veyrune window settings.
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../common.sh"
S=${1:?source directory}
D=$ROOT/Build/Dependencies/Phoc
# shellcheck source=Build/Dependencies/Phoc/Source.lock
. "$D/Source.lock"
downloads=$TMP/src/phoc
mkdir -p "$downloads"
for entry in "${PHOC_FILES[@]}"; do
  file=${entry##* }
  if [ ! -f "$downloads/$file" ]; then
    curl -fsSL --retry 5 -o "$downloads/$file.part" \
      "https://snapshot.debian.org/archive/debian/$DEBIAN_SNAPSHOT/$PHOC_POOL/$file"
    mv "$downloads/$file.part" "$downloads/$file"
  fi
  (cd "$downloads" && sha256sum -c --quiet <<<"$entry")
done
# The checksums above are the trust anchor, so no signature check is needed.
dpkg-source --no-check -x "$downloads/phoc_$PHOC_VERSION.dsc" "$S"

mkdir -p "$S/debian/patches"
for patch in session-lock.patch full-output.patch; do
  cp "$D/$patch" "$S/debian/patches/"
  echo "$patch" >>"$S/debian/patches/series"
done
# Fails here if a patch no longer applies.
dpkg-source --before-build "$S"

cp "$D/veyrune-phoc.pref" "$D/50_veyrune-phoc.gschema.override" "$S/debian/"
cat >>"$S/debian/phoc.install" <<'EOF'
debian/veyrune-phoc.pref etc/apt/preferences.d/
debian/50_veyrune-phoc.gschema.override usr/share/glib-2.0/schemas/
EOF
# Debian's test rule is indented with spaces, so make runs nothing. Run Phoc's own
# tests, which cover the patched compositor while it is not locked. They run in
# parallel: without -noreset the X server resets when one test's connection is the
# last to close, and refuses a test that connects at that moment.
grep -qx 'override_dh_auto_test:' "$S/debian/rules" || { echo "debian/rules has changed" >&2; exit 1; }
sed -i '/^override_dh_auto_test:$/,$d' "$S/debian/rules"
printf 'override_dh_auto_test:\n\tLC_ALL=C.UTF-8 xvfb-run -a -s "-screen 0 1280x1024x24 -noreset" dh_auto_test\n' \
  >>"$S/debian/rules"
# Phoc recommends Phosh, a second graphical environment.
grep -qx ' phosh,' "$S/debian/control" || { echo "debian/control has changed" >&2; exit 1; }
sed -i '/^ phosh,$/d' "$S/debian/control"

{
  cat <<EOF
phoc ($PHOC_LOCAL_VERSION) $DEBIAN_SUITE; urgency=medium

  * Add ext-session-lock-v1 (session-lock.patch).
  * Draw to the last pixel column and row (full-output.patch).
  * Pin this build and set the Veyrune window management defaults.
  * Don't recommend phosh.

 -- Veyrune <root@localhost>  $(date -u -R -d "@$VERSION_STAMP")

EOF
  cat "$S/debian/changelog"
} >"$S/debian/changelog.new"
mv "$S/debian/changelog.new" "$S/debian/changelog"
