#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# install.sh DESTDIR: the parts of upstream nemo-mobile-session that apply to Debian.
# Left out on purpose: the udev rules that make every input device and framebuffer
# world-writable, the charging-only boot state, and the login shell hook and
# environment generator, which would apply the Nemo variables to every session
# (rosemary-glacier applies them to the Glacier session only).
set -eu
d=$1
install -m644 -D -t "$d/usr/lib/systemd/system" services/start-user-session.service services/init-done.service
install -m755 -D bin/init-done "$d/usr/bin/init-done"
install -m644 -D -t "$d/var/lib/environment/nemo" conf/50-nemo-mobile-ui.conf conf/50-nemo-mobile-wayland.conf
install -m644 -D -t "$d/usr/lib/tmpfiles.d" conf/nemo-session-tmp.conf
install -m644 -D -t "$d/usr/lib/systemd/logind.conf.d" conf/50-nemo-powerkey.conf
# Upstream grants these to its fixed "nemo" user; Debian uses a group.
install -m644 -D conf/glacier-user.conf "$d/usr/share/dbus-1/system.d/glacier-user.conf"
sed -i 's/<policy user="nemo">/<policy group="netdev">/' "$d/usr/share/dbus-1/system.d/glacier-user.conf"
