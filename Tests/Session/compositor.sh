#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# compositor.sh TEST PHOC_INI: run each test of TEST as the session of a headless
# phoc of its own, so that no lock is left over, as the unprivileged user that
# Build/test.sh creates. PHOC_INI is the device's compositor configuration.
set -euo pipefail
test=${1:?test binary} ini=${2:?phoc.ini}
user=${VEYRUNE_TEST_USER:?}

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
chmod 755 "$work"
sed 's/^\[output:.*\]$/[output:HEADLESS-1]\nmode = 1080x2400/' "$ini" >"$work/phoc.ini"
chmod 644 "$work/phoc.ini"

# gtest_list_tests indents the test names below their suite's.
tests=$("$test" --gtest_list_tests | sed -n 's/^  \([A-Za-z0-9_]*\).*/CompositorTest.\1/p')
[ -n "$tests" ] || { echo "no tests in $test" >&2; exit 1; }
failed=0
for name in $tests; do
  echo "== $name"
  runtime=$work/$name
  install -d -m 700 -o "$user" "$runtime"
  # phoc's exit status does not show a crash of its session, hence the marker.
  status=0
  runuser -u "$user" -- env XDG_RUNTIME_DIR="$runtime" GSETTINGS_BACKEND=memory \
    WLR_BACKENDS=headless WLR_RENDERER=pixman VEYRUNE_RENDERER=software \
    VEYRUNE_SESSION_BINARY=/usr/libexec/veyrune/veyrune-session \
    timeout 300 phoc -C "$work/phoc.ini" \
    -E "/bin/sh -c '$test --gtest_filter=$name && touch $runtime/passed'" || status=$?
  echo "phoc exited with status $status"
  if [ "$status" -ne 0 ] || [ ! -e "$runtime/passed" ]; then
    echo "FAIL: $name" >&2
    failed=1
  fi
done
exit "$failed"
