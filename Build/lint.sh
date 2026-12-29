#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Run shellcheck over every tracked shell script.
set -euo pipefail
cd "$(dirname "$0")/.."
scripts=()
while IFS= read -r -d '' file; do
  [ ! -L "$file" ] || continue
  case $file in
    *.sh) scripts+=("$file") ;;
    *) if head -n1 "$file" | grep -qE '^#!.*[/ ](sh|bash|dash)( |$)'; then scripts+=("$file"); fi ;;
  esac
done < <(git ls-files -z)
printf 'shellcheck %s\n' "${scripts[@]}"
shellcheck "${scripts[@]}"
