#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# smoke.sh CLIENT: run a smoke test under a headless sway, with EGL on Mesa's
# software rasteriser and then with VEYRUNE_RENDERER=software. A client with
# GraphicsFailure tests is also run to check that a failing EGL is reported.
set -eu
client=$1
config=$(dirname "$0")/sway.conf
runtime=$(mktemp -d)
export XDG_RUNTIME_DIR="$runtime" SWAYSOCK="$runtime/sway.sock" WAYLAND_DISPLAY=wayland-1
export LIBGL_ALWAYS_SOFTWARE=1
sway_pid=
stop() {
  [ -n "$sway_pid" ] || return 0
  kill "$sway_pid" 2>/dev/null || true
  wait "$sway_pid" 2>/dev/null || true
  sway_pid=
}
trap 'stop; rm -rf -- "$runtime"' EXIT
start() {
  rm -f -- "$runtime"/wayland-* "$SWAYSOCK"
  WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman \
    sway -c "$config" >"$runtime/sway.log" 2>&1 &
  sway_pid=$!
  tries=0
  while [ ! -S "$runtime/$WAYLAND_DISPLAY" ] || [ ! -S "$SWAYSOCK" ]; do
    tries=$((tries + 1))
    [ "$tries" -le 100 ] || { cat "$runtime/sway.log"; echo "sway did not start"; exit 1; }
    sleep 0.1
  done
}
# run ARGS...: a fresh compositor, so that no lock is left over.
run() {
  start
  status=0
  "$client" "$@" >"$runtime/client.log" 2>&1 || status=$?
  cat "$runtime/client.log"
  [ "$status" = 0 ] || { echo "--- sway"; cat "$runtime/sway.log"; exit 1; }
  stop
}

echo "== EGL"
run '--gtest_filter=-GraphicsFailure.*'
echo "== software"
export VEYRUNE_RENDERER=software
run '--gtest_filter=-GraphicsFailure.*'
grep -q 'software rendering is active' "$runtime/client.log"
unset VEYRUNE_RENDERER
if "$client" --gtest_list_tests | grep -q '^GraphicsFailure\.'; then
  echo "== no EGL"
  export __EGL_VENDOR_LIBRARY_FILENAMES=/nonexistent
  run '--gtest_filter=GraphicsFailure.*'
fi
