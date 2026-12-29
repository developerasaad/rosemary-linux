#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Check that every tracked C++ file matches .clang-format, showing what differs.
set -euo pipefail
cd "$(dirname "$0")/.."

status=0
while IFS= read -r -d '' file; do
  echo "clang-format $file"
  clang-format-19 --style=file --fallback-style=none "$file" | diff -u "$file" - || status=1
done < <(git ls-files -z -- '*.cpp' '*.h')
exit "$status"
