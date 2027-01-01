#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# install.sh: inside the build root of Build/test-packages.sh, with the packages
# in /build/deb. They must install with their declared dependencies, bring no
# other login manager or graphical environment, and start nothing.
set -euo pipefail
fail() { echo "FAIL: $*" >&2; exit 1; }
ours="veyrune veyrune-vetrio"
apt-get -qq update
# What APT installs on a phone: recommended packages are not part of the plan.
apt-get -s -o APT::Install-Recommends=false install /build/deb/*.deb >/tmp/plan
awk '$1 == "Inst" {print $2}' /tmp/plan | sort >/tmp/planned
[ -s /tmp/planned ] || fail "empty plan"
if grep -xE 'chromium(-common|-sandbox)?|qt6-wayland|xdg-desktop-portal(-gtk)?|evtest|libdrm-tests|kmscube' \
  /tmp/planned; then
  fail "the packages bring a tool or browser that the default system leaves out"
fi
if grep -xE 'phoc|phosh.*|squeekboard|gdm3|sddm|lightdm|lxdm|xdm|nodm|slim|cutefish.*|glacier.*|gnome-shell|gnome-session|plasma-.*' \
  /tmp/planned; then
  fail "the packages bring another login manager or graphical environment"
fi
echo "planned: $(wc -l </tmp/planned) packages"
# A system set up before the theme was the device's keeps its first user's choice.
# The build root has no account tools before the packages bring them.
echo 'earlier:x:1500:1500::/home/earlier:/bin/sh' >>/etc/passwd
echo 'earlier:x:1500:' >>/etc/group
install -d -o earlier -g earlier /home/earlier /home/earlier/.config /home/earlier/.config/veyrune
printf '[interface]\ndark=false\nhour24=true\n' >/home/earlier/.config/veyrune/preferences.ini
mkdir -p /var/lib/veyrune
echo earlier >/var/lib/veyrune/setup-complete

# The device package replaces configuration that initramfs-tools generates, as the
# image build and a first deployment also tell dpkg.
if ! apt-get -y --no-install-recommends -o Dpkg::Options::=--force-confnew install /build/deb/*.deb \
  >/tmp/install.log 2>&1; then
  tail -n 60 /tmp/install.log >&2
  fail "installation"
fi
audit=$(dpkg --audit)
[ -z "$audit" ] || fail "dpkg reports problems: $audit"
for package in $ours; do
  # shellcheck disable=SC2016 # dpkg-query expands the format
  [ "$(dpkg-query -W -f '${db:Status-Abbrev}' "$package")" = "ii " ] || fail "$package is not installed"
  changed=$(dpkg --verify "$package")
  [ -z "$changed" ] || fail "$package: installed files differ: $changed"
done
for binary in veyrune veyrune-interface veyrune-setup veyrune-theme veyrune-settings \
  veyrune-terminal veyrune-files veyrune-file-operations; do
  libraries=$(ldd "/usr/libexec/veyrune/$binary")
  ! grep 'not found' <<<"$libraries" || fail "$binary has unresolved libraries"
done
for program in greetd dbus-update-activation-environment locale-gen useradd chpasswd timedatectl \
  xdg-user-dirs-update; do
  command -v "$program" >/dev/null || fail "$program is missing"
done
# systemd must accept the units and drop-ins; unrelated complaints do not count.
mkdir -m 700 /run/veyrune-verify
{
  systemd-analyze verify --man=no --recursive-errors=no greetd.service veyrune-setup.socket \
    veyrune-theme.socket 'veyrune-theme@0.service' 2>&1 || true
  XDG_RUNTIME_DIR=/run/veyrune-verify systemd-analyze --user verify --man=no --recursive-errors=no \
    veyrune-session.target veyrune-file-operations.service 2>&1 || true
} | tee /tmp/units.log
! grep -i veyrune /tmp/units.log || fail "systemd complains about Veyrune's units"
for unit in pipewire.service pipewire.socket pipewire-pulse.service pipewire-pulse.socket \
  wireplumber.service; do
  [ -f "/usr/lib/systemd/user/$unit.d/veyrune-greeter.conf" ] || fail "$unit runs for the login screen"
done
# The defaults of the session, as GSettings sees them.
apt-get -y -qq --no-install-recommends install libglib2.0-bin >/dev/null
[ "$(GSETTINGS_BACKEND=memory gsettings get org.gnome.desktop.a11y.applications screen-keyboard-enabled)" = true ] ||
  fail "applications are not told of the on-screen keyboard"
# Chromium's flags change in a Veyrune session only.
flags() {
  XDG_CURRENT_DESKTOP=$1 CHROMIUM_FLAGS=--kept sh -c '. /etc/chromium.d/veyrune && echo "$CHROMIUM_FLAGS"'
}
[ "$(flags Other)" = --kept ] || fail "Chromium's flags change outside Veyrune"
[[ "$(flags Veyrune)" == "--kept --ozone-platform=wayland "* ]] || fail "Chromium does not use Wayland"
theme=$(cat /var/lib/veyrune/theme 2>/dev/null || true)
[ "$theme" = light ] || fail "the theme of an earlier setup was not kept: '$theme'"

echo "OK: packages install"
