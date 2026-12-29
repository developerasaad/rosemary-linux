#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# download.sh [core|desktop]: fetch the latest CI build into out/.
. "$(dirname "$0")/common.sh"
PROFILE=${1:-desktop}
cd "$ROOT"
gh release download "build-$PROFILE" --clobber -D "$OUT"
(cd "$OUT" && sha256sum -c "rootfs-$PROFILE.sha256")
