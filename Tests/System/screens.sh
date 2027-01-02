#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# screens.sh OUTPUT_DIR: run the installed veyrune on a headless compositor with
# software rendering, drive it through its test control and capture its screens.
# It fails if veyrune stops, if a wrong password unlocks it or the right one does
# not, or if the navigation gestures do not work. Needs the veyrune packages, grim, foot, xlogo and the test user of
# Build/test.sh, as root in the build root.
set -euo pipefail
out=${1:?output directory}
user=${VEYRUNE_TEST_USER:?}
password=${VEYRUNE_TEST_PASSWORD:?}
run=/tmp/veyrune-screens
log=$run/veyrune.log
pid=
fail() {
  echo "FAIL: screens: $*" >&2
  [ ! -f "$log" ] || tail -n 80 "$log" >&2
  exit 1
}
stop() {
  [ -z "$pid" ] || kill "$pid" 2>/dev/null || true
  pkill -u "$user" -x veyrune 2>/dev/null || true
  pkill -u "$user" -x veyrune-interfa 2>/dev/null || true
  pid=
}
finish() {
  stop
  cp "$log" "$out/veyrune.log" 2>/dev/null || true
}
trap finish EXIT
mkdir -p "$out"
rm -rf -- "$run"
mkdir -m 700 "$run"
chown "$user" "$run"
# Screen capture and the test control exist only with this file of root's.
mkdir -p /etc/veyrune
touch /etc/veyrune/test-hooks

# as_user COMMAND...: in the environment of the test session.
as_user() {
  runuser -u "$user" -- env HOME="/home/$user" XDG_RUNTIME_DIR="$run" "$@"
}
start() { # [veyrune arguments...]
  rm -f -- "$run"/wayland-* "$run/control"
  as_user env XDG_CURRENT_DESKTOP=Veyrune WLR_BACKENDS=headless WLR_RENDERER=pixman VEYRUNE_SCALE=2.75 VEYRUNE_CUTOUT=503,0,74,93 VEYRUNE_CORNER_RADIUS=100 LIBGL_ALWAYS_SOFTWARE=1 \
    VEYRUNE_CONTROL="$run/control" GREETD_SOCK="$run/no-greetd" \
    dbus-run-session /usr/libexec/veyrune/veyrune "$@" >>"$log" 2>&1 &
  pid=$!
  for _ in $(seq 100); do
    [ -p "$run/control" ] && break
    sleep 0.2
  done
  [ -p "$run/control" ] || fail "veyrune did not start"
  # The interface starts as a client of the compositor and draws in software.
  sleep 4
}
socket() {
  find "$run" -maxdepth 1 -name 'wayland-*' ! -name '*.lock' -printf '%f\n' | head -n 1
}
tell() {
  kill -0 "$pid" 2>/dev/null || fail "veyrune stopped before: $*"
  echo "$*" >"$run/control"
  sleep 1.5
}
# expect locked|unlocked: what the lock's authority says now.
expect() {
  tell state
  local state
  state=$(sed -n 's/.*lock state: //p' "$log" | tail -n 1)
  [ "$state" = "$1" ] || fail "expected $1, found '$state'"
}
# front home|application|recents: what the compositor has in front.
front() {
  tell state
  local wanted shown
  case $1 in
    home) wanted=0 ;;
    application) wanted=1 ;;
    recents) wanted=2 ;;
  esac
  shown=$(sed -n 's/.*front: \([0-9]*\) windows.*/\1/p' "$log" | tail -n 1)
  [ "$shown" = "$wanted" ] || fail "expected $1 in front, found '$shown'"
}
# keyboard shown|hidden: whether an application has the on-screen keyboard.
keyboard() {
  tell state
  local wanted=0 shown
  [ "$1" = hidden ] || wanted=1
  shown=$(sed -n 's/.*keyboard: \([01]\)$/\1/p' "$log" | tail -n 1)
  [ "$shown" = "$wanted" ] || fail "expected the keyboard $1"
}
# window NAME: the application of that program runs.
window() {
  pgrep -u "$user" -f "/$1" >/dev/null || fail "$1 does not run"
}
shot() { # name
  kill -0 "$pid" 2>/dev/null || fail "veyrune stopped before the screen $1"
  as_user env WAYLAND_DISPLAY="$(socket)" grim "$run/$1.png" || fail "cannot capture $1"
  cp "$run/$1.png" "$out/$1.png"
}

# Files and folders of the home screen folder, beside the applications.
as_user mkdir -p "/home/$user/Desktop/Projects"
as_user sh -c "echo 'Notes' >'/home/$user/Desktop/notes.txt'"
# The same name in the folder, so that pasting it there has to be asked about.
as_user sh -c "echo 'Other notes' >'/home/$user/Desktop/Projects/notes.txt'"
as_user sh -c "echo 'Todo' >'/home/$user/Desktop/todo.txt'"
start
shot home
# A long press on the Trash launcher, and a tap outside that only closes it.
tell hold 242 191 242 191
shot home-trash-menu
tell tap 196 700
front home
tell open files
sleep 3
window veyrune-files
front application
shot files
# Its first place, the home folder; a long press on a folder opens its menu, and
# Select there starts a selection.
tell tap 196 124
sleep 2
shot files-folder
tell hold 60 164 60 164
shot files-menu
tell tap 150 251
shot files-selection
# Asked for Trash while it runs, the same instance shows it.
tell open files trash:
sleep 1
front application
shot files-trash
# A folder asked for by its address; its overflow menu, a file copied from its
# menu and pasted where the same name is.
tell "open files file:///home/$user/Desktop"
sleep 2
# A file held and carried onto a folder is moved into it. Resting there opens the
# folder, so the file is dropped inside it.
tell carry 60 284 60 164
sleep 1
shot files-dragging
tell lift
sleep 3
[ -f "/home/$user/Desktop/Projects/todo.txt" ] && [ ! -e "/home/$user/Desktop/todo.txt" ] ||
  fail "dragging onto a folder did not move the file"
shot files-dragged
tell "open files file:///home/$user/Desktop"
sleep 2
tell tap 367 66
shot files-overflow
tell tap 100 700
tell hold 60 224 60 224
shot files-file-menu
# Copy. Nothing here opens text, so the menu has no Open above it.
tell tap 150 352
tell tap 196 168
sleep 2
tell hold 196 300 196 300
shot files-empty-menu
tell tap 270 330
sleep 3
shot files-conflict
pkill -u "$user" -f /veyrune-files || true
sleep 1
tell open home
# Something another program puts in Trash while home is up: the launcher fills,
# and its menu then empties it.
trash=/home/$user/.local/share/Trash
as_user sh -c "mkdir -p '$trash/files' '$trash/info' && echo gone >'$trash/files/gone.txt' &&
  printf '[Trash Info]\nPath=/home/$user/gone.txt\nDeletionDate=2026-12-31T10:00:00\n' \
    >'$trash/info/gone.txt.trashinfo'"
sleep 2
shot home-trash-full
tell hold 242 191 242 191
shot home-trash-full-menu
tell tap 196 700
tell open settings
sleep 3
window veyrune-settings
shot settings
tell open settings wifi
shot settings-network
tell open settings display
shot settings-display
# The timeout is chosen from a dropdown below its row; a tap outside closes it.
tell tap 196 263
shot settings-dropdown
tell tap 196 700
tell open settings about
shot settings-about
tell open settings advanced
shot settings-advanced
# Back goes back in the application: from a screen to the root, there by a swipe
# from the edge, whose indicator shows while the finger is down. At the root it
# minimizes; the process goes on and comes back as it was.
tell open settings display
tell back
front application
tell open settings display
tell drag 2 420 70 420
shot back-gesture
tell lift
sleep 1
shot settings-back
front application
settings=$(pgrep -u "$user" -f /veyrune-settings)
tell back
front home
[ "$(pgrep -u "$user" -f /veyrune-settings)" = "$settings" ] || fail "Back ended Settings"
tell open settings
sleep 2
front application
[ "$(pgrep -u "$user" -f /veyrune-settings)" = "$settings" ] || fail "Settings started again"
pkill -u "$user" -f /veyrune-settings || true
sleep 1
tell open home
tell open quick
shot quick-settings
tell open notifications
shot notifications
# A question over the shade, which it softens in turn.
tell open dialog
shot dialog-over-notifications
tell open home
# The shade half way down under a finger.
tell drag 300 6 300 380
shot quick-settings-half
tell lift
tell open power
shot power-menu
tell open home
tell open terminal
sleep 3
window veyrune-terminal
tell "type echo Veyrune terminal"
tell return
shot terminal
# The shell has nowhere to go back to: Back minimizes Terminal.
tell back
front home
window veyrune-terminal
pkill -u "$user" -x veyrune-termina
sleep 1
tell open home

# An X11 application through Xwayland, maximized like any other.
as_user env DISPLAY=:0 xlogo >>"$log" 2>&1 &
sleep 5
pgrep -u "$user" -x xlogo >/dev/null || fail "the X11 application does not run"
shot application-x11
pkill -u "$user" -x xlogo || true
sleep 2
# An application: between the status bar and the navigation bar.
as_user env WAYLAND_DISPLAY="$(socket)" foot >>"$log" 2>&1 &
client=$!
sleep 3
pgrep -u "$user" -x foot >/dev/null || fail "the test application does not run"
shot application
# The keyboard comes with a tap on the text, not with the focus: here on the line
# of the terminal's cursor, below the status bar.
keyboard hidden
tell tap 100 54
keyboard shown
tell "type echo typed into the application"
tell return
shot application-input
front application
# A swipe up from the navigation area minimizes it; the application goes on.
tell swipe 196 862 196 300
front home
pgrep -u "$user" -x foot >/dev/null || fail "minimizing ended the application"
# A swipe up held from home brings recents over it; shown while the finger is
# still down, and in front once it lifts.
tell drag 196 862 196 500
shot home-to-recents-held
tell lift
front recents
tell tap 196 430
front application
tell swipe 196 862 196 300
front home
# A swipe up held there opens recents, and a tap on the card restores it.
tell hold 196 862 196 500
front recents
shot recents
tell tap 196 430
front application
# A swipe up on its card closes it.
tell recents
tell swipe 196 430 196 40
sleep 2
! pgrep -u "$user" -x foot >/dev/null || fail "dismissing the card did not close the application"
shot recents-empty
kill "$client" 2>/dev/null || true
tell open home
# A folder made from home is named in place, on its tile.
tell hold 150 700 150 700
shot home-menu
tell tap 200 508
sleep 1
shot home-naming
tell "type Reports"
tell return
sleep 3
shot home-named
[ -d "/home/$user/Desktop/Reports" ] || fail "naming a new folder on home did not make it"
# The light theme, as the device keeps it, on every surface at once.
mkdir -p /var/lib/veyrune
echo light >/var/lib/veyrune/theme
sleep 2
shot home-light
tell open quick
shot quick-settings-light
tell open dialog
shot dialog-light
tell open home
echo dark >/var/lib/veyrune/theme
sleep 2
# Locked from recents: unlocking returns there.
tell recents
tell open lock
# Locking by the power key path also turns the display off; the same path turns
# it on again.
tell open lock
shot lock
# A tap leaves the lock screen; a swipe up brings the password screen.
tell tap 196 400
shot lock-tapped
tell swipe 196 750 196 300
shot lock-entry
# The theme turns while locked, and the password screen with it.
echo light >/var/lib/veyrune/theme
sleep 2
shot lock-entry-light
echo dark >/var/lib/veyrune/theme
sleep 2
tell swipe 196 300 196 750
shot lock-returned
tell swipe 196 750 196 300
tell "type not-$password"
tell return
sleep 4
shot lock-rejected
expect locked
tell "type $password"
tell return
sleep 3
shot unlocked
expect unlocked
front recents
stop
sleep 1

# The login screen's setup assistant, as after an interrupted setup.
mkdir -p /var/lib/veyrune
echo nobody-yet >/var/lib/veyrune/setup-pending
start --greeter
shot setup
rm -f /var/lib/veyrune/setup-pending
stop
sleep 1
start --greeter
shot login

echo "OK: screens in $out"
