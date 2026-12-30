#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# veyrune-session-select against a stand-in for systemctl.
set -eu
script=$(cd "$(dirname "$0")/.." && pwd)/System/Session/Data/veyrune-session-select
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export STATE="$work/state"
mkdir -p "$work/bin"

# Units are files: installed/ holds their ExecStart, active/ and enabled/ their
# state, and a unit in broken/ does not start.
cat >"$work/bin/systemctl" <<'EOF'
#!/bin/sh
echo "$*" >>"$STATE/calls"
case $1 in
  show)
    case $2 in
      --property=LoadState) if [ -e "$STATE/installed/$4" ]; then echo loaded; else echo not-found; fi ;;
      --property=ExecStart) cat "$STATE/installed/$4" ;;
    esac ;;
  is-active) [ -e "$STATE/active/$3" ] ;;
  stop) rm -f "$STATE/active/$2" ;;
  start) [ ! -e "$STATE/broken/$2" ] && touch "$STATE/active/$2" ;;
  enable) touch "$STATE/enabled/$3" ;;
  disable) rm -f "$STATE/enabled/$2" ;;
  *) exit 99 ;;
esac
EOF
cat >"$work/bin/id" <<'EOF'
#!/bin/sh
echo "${FAKE_UID:-0}"
EOF
chmod +x "$work/bin/systemctl" "$work/bin/id"
PATH="$work/bin:$PATH"

# As on the phone: Cutefish runs and starts at boot; greetd is installed.
reset() {
  rm -rf -- "$STATE"
  mkdir -p "$STATE/installed" "$STATE/active" "$STATE/enabled" "$STATE/broken"
  : >"$STATE/calls"
  echo "argv[]=/usr/sbin/greetd --config /etc/veyrune/greetd.toml ;" >"$STATE/installed/greetd.service"
  echo "argv[]=/usr/bin/cutefish-dm ;" >"$STATE/installed/cutefish-dm.service"
  touch "$STATE/active/cutefish-dm.service" "$STATE/enabled/cutefish-dm.service"
}
units() { ls "$STATE/$1"; }
check() { # description expected actual
  if [ "$2" != "$3" ]; then
    echo "FAIL: $1: expected '$2', got '$3'" >&2
    cat "$STATE/calls" >&2
    exit 1
  fi
}
select_session() { sh "$script" "$@" >/dev/null 2>&1; }

reset
select_session try veyrune
check "try: veyrune runs" greetd.service "$(units active)"
check "try: cutefish still starts at boot" cutefish-dm.service "$(units enabled)"

reset
select_session default veyrune
check "default: veyrune runs" greetd.service "$(units active)"
check "default: veyrune starts at boot" greetd.service "$(units enabled)"

select_session try cutefish
check "try back: cutefish runs" cutefish-dm.service "$(units active)"
check "try back: veyrune still starts at boot" greetd.service "$(units enabled)"

select_session default cutefish
check "default back: cutefish runs" cutefish-dm.service "$(units active)"
check "default back: cutefish starts at boot" cutefish-dm.service "$(units enabled)"

reset
touch "$STATE/broken/greetd.service"
if select_session default veyrune; then
  check "a session that fails is reported" failure success
fi
check "broken: cutefish runs again" cutefish-dm.service "$(units active)"
check "broken: the default is unchanged" cutefish-dm.service "$(units enabled)"

reset
echo "argv[]=/usr/sbin/greetd ;" >"$STATE/installed/greetd.service"
if select_session try veyrune; then
  check "greetd without Veyrune's setup is refused" failure success
fi
check "unconfigured: cutefish keeps running" cutefish-dm.service "$(units active)"

reset
rm "$STATE/installed/greetd.service"
if select_session try veyrune; then
  check "a missing session is refused" failure success
fi
check "missing: cutefish keeps running" cutefish-dm.service "$(units active)"

reset
export FAKE_UID=1000
if select_session try veyrune; then
  check "only root may switch" failure success
fi
unset FAKE_UID
for arguments in "" "try" "try gnome" "purge veyrune" "try veyrune now"; do
  status=0
  # shellcheck disable=SC2086 # the words are separate arguments
  select_session $arguments || status=$?
  check "usage: '$arguments'" 2 "$status"
done
check "refusals change nothing" cutefish-dm.service "$(units active)"
echo "OK: veyrune-session-select"
