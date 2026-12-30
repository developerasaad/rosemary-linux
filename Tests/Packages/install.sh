#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# install.sh: inside the build root of Build/test-packages.sh, with the packages
# in /build/deb. They must install with their declared dependencies, bring no
# other login manager or graphical environment, start nothing, and leave the
# display manager that is already there.
set -euo pipefail
fail() { echo "FAIL: $*" >&2; exit 1; }
ours="veyrune-shell veyrune-session veyrune-vetrio phoc"
apt-get -qq update

# A display manager that already holds the alias, as on a phone with a session.
mkdir -p /etc/systemd/system
printf '[Service]\nExecStart=/bin/true\n[Install]\nAlias=display-manager.service\n' \
  >/usr/lib/systemd/system/other-dm.service
ln -s /usr/lib/systemd/system/other-dm.service /etc/systemd/system/display-manager.service

# What APT would pull in on a phone, which installs recommended packages too.
apt-get -s -o APT::Install-Recommends=true install /build/deb/*.deb >/tmp/plan
awk '$1 == "Inst" {print $2}' /tmp/plan | sort >/tmp/planned
[ -s /tmp/planned ] || fail "empty plan"
if grep -xE 'phosh.*|gdm3|sddm|lightdm|lxdm|xdm|nodm|slim|cutefish-dm|gnome-shell|gnome-session|plasma-.*' \
  /tmp/planned; then
  fail "the packages bring another login manager or graphical environment"
fi
echo "with recommended packages: $(wc -l </tmp/planned) packages"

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
for binary in veyrune-shell veyrune-session; do
  libraries=$(ldd "/usr/libexec/veyrune/$binary")
  ! grep 'not found' <<<"$libraries" || fail "$binary has unresolved libraries"
done
# The programs that the units and scripts run.
for program in phoc greetd squeekboard Xwayland veyrune-session-select; do
  command -v "$program" >/dev/null || fail "$program is missing"
done

# Nothing took over: the alias is unchanged, and no unit of the session or of
# greetd is pulled in at boot or login.
[ "$(readlink /etc/systemd/system/display-manager.service)" = /usr/lib/systemd/system/other-dm.service ] ||
  fail "the display manager changed"
if find /etc/systemd /usr/lib/systemd -path '*.wants/*' \
  \( -name 'greetd*' -o -name 'veyrune*' \) | grep .; then
  fail "a unit is enabled"
fi

# systemd must accept the units and drop-ins; unrelated complaints do not count.
mkdir -m 700 /run/veyrune-verify
{
  systemd-analyze verify --man=no --recursive-errors=no greetd.service 2>&1 || true
  XDG_RUNTIME_DIR=/run/veyrune-verify systemd-analyze --user verify --man=no --recursive-errors=no \
    veyrune-session.target veyrune-session.service veyrune-shell.service veyrune-keyboard.service \
    2>&1 || true
} | tee /tmp/units.log
! grep -i veyrune /tmp/units.log || fail "systemd complains about Veyrune's units"
for unit in pipewire.service pipewire.socket pipewire-pulse.service pipewire-pulse.socket \
  wireplumber.service filter-chain.service; do
  [ -f "/usr/lib/systemd/user/$unit.d/veyrune-greeter.conf" ] || fail "$unit runs for the login screen"
done

# The defaults of the session, as GSettings sees them.
apt-get -y -qq --no-install-recommends install libglib2.0-bin >/dev/null
setting() { GSETTINGS_BACKEND=memory gsettings get "$@"; }
[ "$(setting org.gnome.desktop.a11y.applications screen-keyboard-enabled)" = true ] ||
  fail "the on-screen keyboard does not open by itself"
[ "$(setting sm.puri.phoc auto-maximize)" = true ] || fail "phoc does not maximize"

# Chromium's flags change in a Veyrune session only.
flags() {
  XDG_CURRENT_DESKTOP=$1 CHROMIUM_FLAGS=--kept sh -c '. /etc/chromium.d/veyrune && echo "$CHROMIUM_FLAGS"'
}
[ "$(flags Other)" = --kept ] || fail "Chromium's flags change outside Veyrune"
[[ "$(flags Veyrune)" == "--kept --ozone-platform=wayland "* ]] || fail "Chromium does not use Wayland"
echo "OK: packages install"
