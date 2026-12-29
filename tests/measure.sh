#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Idle resource snapshot of the running system. Run on the phone as root:
#   ssh root@172.16.42.1 sh -s < tests/measure.sh
# Compare only snapshots taken with the same kernel, network state, screen state
# and time since boot. PSS divides shared pages between the processes that map
# them, so it can be summed; RSS cannot.
set -u

echo "== system"
uname -r
printf 'uptime_s '; cut -d' ' -f1 /proc/uptime
for b in /sys/class/backlight/*; do [ -r "$b/brightness" ] && echo "backlight $(cat "$b/brightness")/$(cat "$b/max_brightness")"; done
for c in /sys/class/drm/card*-DSI-*; do [ -r "$c/dpms" ] && echo "panel $(cat "$c/enabled") dpms=$(cat "$c/dpms")"; done

echo "== memory (MiB)"
awk '/^(MemTotal|MemAvailable|MemFree|Cached|Shmem|SUnreclaim|SwapTotal|SwapFree):/ {printf "%s %.0f\n", $1, $2/1024}' /proc/meminfo
awk '/^MemTotal:/{t=$2} /^MemAvailable:/{a=$2} END{printf "Used(total-available): %.0f\n", (t-a)/1024}' /proc/meminfo

echo "== PSS (MiB)"
snap=$(mktemp)
for d in /proc/[0-9]*; do
  p=${d#/proc/}
  pss=$(awk '/^Pss:/{print $2}' "$d/smaps_rollup" 2>/dev/null)
  [ -n "$pss" ] || continue
  unit=$(sed -n 's|^0::.*/||p' "$d/cgroup" 2>/dev/null)
  echo "$pss $(cat "$d/comm" 2>/dev/null) $p $unit"
done | sort -rn >"$snap"
awk '{t+=$1} END{printf "total_userspace %.0f in %d processes\n", t/1024, NR}' "$snap"
head -n 20 "$snap" | awk '{printf "%7.1f %-18s %s\n", $1/1024, $2, $4}'

echo "== GPU memory per DRM client (MiB, from fdinfo)"
for f in /proc/[0-9]*/fdinfo/*; do
  grep -qs '^drm-driver:.*panfrost' "$f" || continue
  p=${f#/proc/}; p=${p%%/*}
  awk -v p="$p" -v n="$(cat /proc/"$p"/comm)" '
    /^drm-client-id:/{id=$2} /^drm-resident-/{m=$2; if ($3=="KiB") m/=1024; else if ($3!="MiB") m/=1048576; r+=m}
    END{printf "%s %s %s %.1f\n", id, n, p, r}' "$f"
done 2>/dev/null | sort -u -k1,1 | awk '{printf "%7.1f %s\n", $4, $2; t+=$4} END{printf "%7.1f total\n", t}'

echo "== CPU busy over 60 s (percent of all cores)"
read -r _ u n s i w q sq st _ </proc/stat
b1=$((u+n+s+q+sq+st)); t1=$((b1+i+w))
sleep 60
read -r _ u n s i w q sq st _ </proc/stat
b2=$((u+n+s+q+sq+st)); t2=$((b2+i+w))
awk -v b=$((b2-b1)) -v t=$((t2-t1)) 'BEGIN{printf "%.2f\n", 100*b/t}'

echo "== boot"
systemd-analyze time 2>&1
rm -f "$snap"
