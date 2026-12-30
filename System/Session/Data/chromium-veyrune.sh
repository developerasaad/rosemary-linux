# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# shellcheck shell=sh
# /etc/chromium.d/veyrune, sourced by /usr/bin/chromium: in a Veyrune session,
# Chromium runs on Wayland and its input method reaches the on-screen keyboard.
# Other sessions keep their own flags.
case ":${XDG_CURRENT_DESKTOP:-}:" in
  *:Veyrune:*)
    export CHROMIUM_FLAGS="$CHROMIUM_FLAGS --ozone-platform=wayland --enable-wayland-ime"
    export CHROMIUM_FLAGS="$CHROMIUM_FLAGS --wayland-text-input-version=3"
    ;;
esac
