#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Move headers, pkg-config, CMake, qmake and library symlink files from debian/tmp
# into the -dev package, the rest into the runtime package.
set -eu
rm -rf debian/tmp/opt debian/*/opt
[ -d debian/tmp ] || exit 0
main=$(dh_listpackages | grep -v -- '-dev$' | head -n1)
dev=$(dh_listpackages | grep -- '-dev$' | head -n1 || true)
if [ -n "$dev" ]; then
	(
		cd debian/tmp
		for p in usr/include usr/lib/pkgconfig usr/lib/*/pkgconfig usr/share/pkgconfig \
			usr/lib/cmake usr/lib/*/cmake usr/lib/*/qt6/mkspecs usr/share/qt6/mkspecs \
			usr/lib/*/qt6/metatypes; do
			[ -e "$p" ] || continue
			mkdir -p "../$dev/$(dirname "$p")"
			cp -a "$p" "../$dev/$p"
			rm -rf "$p"
		done
		for l in usr/lib/*.so usr/lib/*/*.so; do
			[ -L "$l" ] || continue
			mkdir -p "../$dev/$(dirname "$l")"
			mv "$l" "../$dev/$l"
		done
	)
fi
mkdir -p "debian/$main"
cp -a debian/tmp/. "debian/$main/"
rm -rf debian/tmp
