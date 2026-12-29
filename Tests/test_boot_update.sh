#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The single-quoted stubs are written out literally.
# shellcheck disable=SC2016
# Failure handling of rosemary-boot-update, with its paths moved into a temporary
# directory and its commands stubbed. Writes no real partition.
# Run from the repository root: sh Tests/test_boot_update.sh
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d)
trap 'rm -rf -- "$t"' EXIT

sed -e "s|/etc/rosemary/cmdline|$t/cmdline|" \
	-e "s|^img=/boot/|img=$t/|" \
	-e "s|/proc/device-tree/compatible|$t/compatible|" \
	-e "s|^part=.*|part=$t/boot_a|" \
	-e 's|\[ -b |[ -f |' \
	"$root/Devices/Xiaomi/Rosemary/Configuration/usr/sbin/rosemary-boot-update" >"$t/update"
for line in "cmdline=\$(cat $t/cmdline)" "img=$t/rosemary-boot.img" "part=$t/boot_a" "[ -f \"\$part\" ]"; do
	grep -qF "$line" "$t/update" || { echo "cannot redirect the script: $line" >&2; exit 1; }
done

mkdir "$t/bin"
stub() {
	printf '#!/bin/sh\n%s\n' "$2" >"$t/bin/$1"
	chmod +x "$t/bin/$1"
}

reset() {
	stub rosemary-mkbootimg 'printf "new image %s" "$4" >"$5"'
	stub logger 'echo "$*" >>"'"$t"'/journal"'
	stub stat 'wc -c <"$3" | tr -d " "'
	stub dd 'for a; do case $a in if=*) i=${a#if=} ;; of=*) o=${a#of=} ;; esac; done; cat "$i" >"$o"'
	stub cmp 'exit 0'
	echo 'console=test' >"$t/cmdline"
	echo 'xiaomi,rosemary' >"$t/compatible"
	echo 'old image' >"$t/boot_a"
	rm -f "$t/journal" "$t/rosemary-boot.img"
}

run() {
	status=0
	PATH="$t/bin:$PATH" sh "$t/update" 7.4.0-test >"$t/output" 2>&1 || status=$?
}

check() {
	"$@" || { echo "FAIL: $case: $*" >&2; cat "$t/output" >&2; exit 1; }
}

failed_with() {
	check [ "$status" -ne 0 ]
	check grep -qF "$1" "$t/output"
	check grep -qF "$1" "$t/journal"
}

case=success; reset; run
check [ "$status" -eq 0 ]
check [ "$(cat "$t/boot_a")" = "new image console=test" ]

case="not a rosemary"; reset; echo other >"$t/compatible"; run
check [ "$status" -eq 0 ]
check [ "$(cat "$t/boot_a")" = "old image" ]

case="missing command line"; reset; rm "$t/cmdline"; run
failed_with "boot_a is unchanged"
check [ "$(cat "$t/boot_a")" = "old image" ]

case="image build fails"; reset; stub rosemary-mkbootimg 'exit 1'; run
failed_with "cannot build the boot image"
check [ "$(cat "$t/boot_a")" = "old image" ]

case="missing partition"; reset; rm "$t/boot_a"; run
failed_with "is not a block device"
check [ ! -e "$t/boot_a" ]

case="write fails"; reset; stub dd 'exit 1'; run
failed_with "writing boot_a failed"

case="verification fails"; reset; stub cmp 'exit 1'; run
failed_with "boot_a verification failed"

# The hook must hand the status on to run-parts.
case=hook; reset
sed "s|/usr/sbin/rosemary-boot-update|$t/fail|" \
	"$root/Devices/Xiaomi/Rosemary/Configuration/etc/initramfs/post-update.d/zz-rosemary-boot" >"$t/hook"
printf '#!/bin/sh\nexit 3\n' >"$t/fail"
chmod +x "$t/fail"
status=0
sh "$t/hook" 7.4.0-test >"$t/output" 2>&1 || status=$?
check [ "$status" -eq 3 ]

echo "OK: rosemary-boot-update"
