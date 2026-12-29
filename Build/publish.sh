#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Publish the artifacts in out/release as a GitHub release. Only the manual
# release run of the workflow calls this.
set -euo pipefail
cd "$(dirname "$0")/.."
R=out/release
for d in "$R/packages" "$R/image"; do (cd "$d" && sha256sum --quiet -c SHA256SUMS); done
assets=$R/assets
mkdir "$assets"
# Two calls, because one cp refuses names that both directories have. The image's
# SOURCES holds everything in the packages' one.
cp "$R"/packages/* "$assets/"
cp "$R"/image/* "$assets/"
(cd "$assets" && rm SHA256SUMS && sha256sum -- * > ../SHA256SUMS && mv ../SHA256SUMS .)
tag=veyrune-$(date -u +%Y%m%d)-${GITHUB_RUN_NUMBER:?}
gh release create "$tag" --prerelease --target "${GITHUB_SHA:?}" --title "$tag" \
  --notes "Built from $GITHUB_SHA by run ${GITHUB_RUN_ID:?}. Not verified on a device." "$assets"/*
