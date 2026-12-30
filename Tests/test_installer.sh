#!/bin/bash
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# The Installer against the root file system of this run. The "phone" is that file
# system in a chroot, reached through an ssh stand-in; dpkg, APT, the key
# provisioning script and the file transfers are the real ones. Fastboot is a
# stand-in that records what it is asked to write. This covers no kernel, USB
# link or boot. Needs the image job's outputs, sudo and a native arm64 host.
#
# The single-quoted stand-ins are written out literally.
# shellcheck disable=SC2016
# shellcheck source=Build/common.sh
. "$(dirname "$0")/../Build/common.sh"
W=$(sudo mktemp -d -p "$TMP/build" installer.XXXXXX)
sudo chown "$(id -u):$(id -g)" "$W"
P=$W/phone
T=$W/testboot
# The listeners run under sudo, so find them by their command line.
stop_listeners() {
  sudo pkill -f '[s]ystemd-socket-activate .*127.0.0.1:2222' || true
  sudo pkill -f '[n]c -l -p 2222' || true
}
cleanup() {
  stop_listeners
  ! mountpoint -q "$T/proc" || sudo umount "$T/proc"
  ! mountpoint -q "$P/proc" || sudo umount "$P/proc"
  sudo rm -rf --one-file-system -- "$W"
}
trap cleanup EXIT
case=setup
fail() {
  echo "FAIL: $case: $*" >&2
  [ ! -f "$W/out" ] || cat "$W/out" >&2
  exit 1
}
check() { "$@" || fail "$*"; }
# run COMMAND...: keep the output and status.
run() {
  status=0
  "$@" >"$W/out" 2>&1 || status=$?
}
said() { grep -qF -- "$1" "$W/out" || fail "output lacks '$1'"; }
in_phone() { sudo chroot "$P" /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin "$@"; }

sudo mkdir "$P"
zstd -q -dc "$OUT/rootfs-core.tar.zst" | sudo tar -x --numeric-owner -C "$P"
release=$(ls "$P/usr/lib/modules")
for node in "null 3" "zero 5" "urandom 9"; do
  [ -e "$P/dev/${node% *}" ] || sudo mknod -m 666 "$P/dev/${node% *}" c 1 "${node#* }"
done
sudo mkdir -p "$P/proc/device-tree" "$P/dev/disk/by-partlabel"
printf 'xiaomi,rosemary\0mediatek,mt6785\0' | sudo tee "$P/proc/device-tree/compatible" >/dev/null
sudo cp "$OUT/boot.img" "$P/dev/disk/by-partlabel/boot_a"
sudo truncate -s 64M "$P/dev/disk/by-partlabel/boot_a"
# The chroot has the host's kernel release and no running service manager.
printf '#!/bin/sh\n[ "$*" != -r ] || { echo %s; exit; }\nexec /usr/bin/uname "$@"\n' "$release" |
  sudo tee "$P/usr/local/sbin/uname" >/dev/null
printf '#!/bin/sh\n[ "$*" != reboot ] || { touch /root/rebooted; exit; }\nexec /usr/bin/systemctl "$@"\n' |
  sudo tee "$P/usr/local/sbin/systemctl" >/dev/null
sudo chmod 755 "$P/usr/local/sbin/uname" "$P/usr/local/sbin/systemctl"

export VEYRUNE_PRIVATE=$W/private VEYRUNE_PHONE=127.0.0.1
mkdir -p "$W/bin" "$VEYRUNE_PRIVATE"
ssh-keygen -q -t ed25519 -N '' -C test -f "$VEYRUNE_PRIVATE/dev_ed25519"
# Like sshd, the stand-in admits the key only once the device holds it.
cat >"$W/bin/ssh" <<EOF
#!/bin/sh
while [ \$# -gt 0 ]; do case \$1 in -i | -o) shift 2 ;; root@*) shift; break ;; *) exit 64 ;; esac; done
sudo grep -qF "\$(cut -d' ' -f2 '$VEYRUNE_PRIVATE/dev_ed25519.pub')" '$P/root/.ssh/authorized_keys' 2>/dev/null || exit 255
exec sudo chroot '$P' /usr/bin/env -i HOME=/root LANG=C.UTF-8 \
  PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin sh -c "\$*"
EOF
cat >"$W/bin/fastboot" <<EOF
#!/bin/sh
[ "\$1" != devices ] || { printf 'TEST\tfastboot\n'; exit; }
shift 2
case "\$1 \${2:-}" in
  "getvar product") echo "product: \${PRODUCT:-secret}" >&2 ;;
  "getvar current-slot") echo 'current-slot: a' >&2 ;;
  "getvar unlocked") echo 'unlocked: yes' >&2 ;;
  "getvar partition-size:boot_a") echo 'partition-size:boot_a: 0x4000000' >&2 ;;
  "getvar partition-size:userdata") echo 'partition-size:userdata: 0x1800000000' >&2 ;;
  *) echo "\$*" >>'$W/fastboot.log' ;;
esac
EOF
chmod 755 "$W/bin/ssh" "$W/bin/fastboot"
export PATH=$W/bin:$PATH
packages=$OUT/release/packages
image=$OUT/release/image

case="test boot system: a bad key is refused by busybox"
sudo cp -a "$TMP/build/testboot-root" "$T"
sudo mount -t proc proc "$T/proc"
sudo mknod -m 666 "$T/dev/null" c 1 3
sudo chroot "$T" /bin/busybox --install -s /bin
# The command of Boot/Testboot/init.
listen_testboot() {
  sudo chroot "$T" /bin/nc -l -p 2222 -e /usr/sbin/rosemary-provision-key /root/.ssh/authorized_keys &
  listener=$!
  sleep 2
}
listen_testboot
run python3 -B "$ROOT/Installer/send-key.py" 127.0.0.1 2222 <<<'ssh-rsa AAAA'
check [ "$status" -eq 1 ]
said "refused: not an ssh-ed25519 public key"
wait "$listener" || true
check sudo test ! -e "$T/root/.ssh/authorized_keys"

case="test boot system: Provision.sh --key-only"
listen_testboot
run "$ROOT/Installer/Provision.sh" --key-only
check [ "$status" -eq 0 ]
wait "$listener" || true
check sudo cmp "$T/root/.ssh/authorized_keys" "$VEYRUNE_PRIVATE/dev_ed25519.pub"

# A new installation: firmware fixtures and an account, one file missing at first.
mkdir -p "$VEYRUNE_PRIVATE/firmware/device" "$VEYRUNE_PRIVATE/firmware/vendor"
grep -v '^#' "$image/Firmware.list" | grep . >"$W/firmware"
while IFS= read -r file; do
  mkdir -p "$(dirname "$VEYRUNE_PRIVATE/firmware/vendor/$file")"
  echo "$file" >"$VEYRUNE_PRIVATE/firmware/vendor/$file"
done <"$W/firmware"
printf 'tester:%s\n' "$(openssl passwd -6 not-a-real-password)" >"$VEYRUNE_PRIVATE/account"
first=$(head -n1 "$W/firmware")
mv "$VEYRUNE_PRIVATE/firmware/vendor/$first" "$W/held-back"

case="missing firmware is reported before anything changes"
run "$ROOT/Installer/Provision.sh" "$image"
check [ "$status" -ne 0 ]
said "missing: $VEYRUNE_PRIVATE/firmware/{device,vendor}/$first"
check sudo test ! -e "$P/root/.ssh/authorized_keys"
mv "$W/held-back" "$VEYRUNE_PRIVATE/firmware/vendor/$first"

case="provisioning a new installation"
sudo systemd-socket-activate --accept --inetd -l 127.0.0.1:2222 \
  chroot "$P" /usr/sbin/rosemary-provision-key /root/.ssh/authorized_keys &
listener=$!
sleep 2
run "$ROOT/Installer/Provision.sh" "$image"
stop_listeners
check [ "$status" -eq 0 ]
while IFS= read -r file; do
  check [ "$(sudo cat "$P/usr/lib/firmware/$file")" = "$file" ]
done <"$W/firmware"
check [ "$(sudo stat -c %a "$P/usr/lib/firmware/$first")" = 644 ]
check sudo grep -q '^tester:\$6\$' "$P/etc/shadow"
check sudo test -e "$P/root/rebooted"

# Without --boot, Deploy.sh installs only what it is given, so the Debian packages
# that the new ones need are installed first, from the list in its refusal.
case="Debian dependencies are installed before the deployment"
sudo cp --remove-destination /etc/resolv.conf "$P/etc/resolv.conf"
# No service starts in the stand-in, as none is started by the phone's installation.
printf '#!/bin/sh\nexit 101\n' | sudo tee "$P/usr/sbin/policy-rc.d" >/dev/null
sudo chmod 755 "$P/usr/sbin/policy-rc.d"
in_phone apt-get -qq update >"$W/out" 2>&1 || fail "apt-get update"
run "$ROOT/Installer/Deploy.sh" "$packages"
check [ "$status" -ne 0 ]
said "the plan can rebuild the boot image: "
read -ra needed <<<"$(sed -n 's/^the plan can rebuild the boot image: //p' "$W/out")"
# Maintainer scripts need /proc, which hides the device tree of the stand-in.
sudo mount -t proc proc "$P/proc"
in_phone DEBIAN_FRONTEND=noninteractive apt-get install -y --no-remove "${needed[@]}" >"$W/out" 2>&1 ||
  fail "installing ${needed[*]}"
sudo umount "$P/proc"
sudo rm "$P/usr/sbin/policy-rc.d"
# The state of the phone this replaces: device files copied by hand, owned by no
# package and differing from the new ones.
case="hand-copied state"
in_phone dpkg -P "veyrune-device-$DEVICE_CODENAME" >"$W/out" 2>&1 || fail "purge"
configuration=$DEVICE_DIR/Configuration
(cd "$configuration" && find . -type f ! -path ./etc/fstab ! -path ./etc/hostname ! -path ./etc/hosts) |
  while IFS= read -r file; do
    sudo install -D -m "$(stat -c %a "$configuration/$file")" "$configuration/$file" "$P/$file"
    case $file in
      ./etc/rosemary/cmdline) sudo sed -i 's/$/ handcopied=1/' "$P/$file" ;;
      *) echo '# hand-copied' | sudo tee -a "$P/$file" >/dev/null ;;
    esac
  done
state() { sudo sha256sum "$P/var/lib/dpkg/status" "$P/etc/rosemary/cmdline" "$P/usr/sbin/rosemary-boot-update"; }
before=$(state)

case="plan only"
run "$ROOT/Installer/Deploy.sh" "$packages"
check [ "$status" -eq 0 ]
said "left out: linux-image-"
said "--- /etc/rosemary/cmdline (owned by no package)"
said "--- /usr/sbin/rosemary-boot-update (owned by no package)"
said "Inst veyrune-device-$DEVICE_CODENAME"
said "plan only"
check [ "$(state)" = "$before" ]

case="an undeclared removal stops the deployment"
sudo mkdir -p "$P/root/breaker/DEBIAN"
printf '%s\n' 'Package: breaker' 'Version: 1' 'Architecture: all' 'Maintainer: test <test@localhost>' \
  "Conflicts: veyrune-device-$DEVICE_CODENAME" 'Description: conflicts with the device package' |
  sudo tee "$P/root/breaker/DEBIAN/control" >/dev/null
in_phone dpkg-deb -b /root/breaker /root/breaker.deb >"$W/out" 2>&1 || fail "build breaker"
in_phone dpkg -i /root/breaker.deb >"$W/out" 2>&1 || fail "install breaker"
before=$(state)
run "$ROOT/Installer/Deploy.sh" "$packages" --apply
check [ "$status" -ne 0 ]
said "removes undeclared packages: breaker"
check [ "$(state)" = "$before" ]
check [ ! -e "$VEYRUNE_PRIVATE/recovery" ]

case="apply with a declared removal"
boot_before=$(sudo sha256sum "$P/dev/disk/by-partlabel/boot_a")
run "$ROOT/Installer/Deploy.sh" "$packages" --apply --remove breaker
check [ "$status" -eq 0 ]
check [ "$(in_phone dpkg-query -W -f '${db:Status-Abbrev}' "veyrune-device-$DEVICE_CODENAME")" = "ii " ]
check [ -z "$(in_phone dpkg --verify "veyrune-device-$DEVICE_CODENAME")" ]
for package in phoc veyrune-vetrio veyrune-shell veyrune-session; do
  check [ "$(in_phone dpkg-query -W -f '${db:Status-Abbrev}' "$package")" = "ii " ]
done
check sudo cmp "$P/etc/rosemary/cmdline" "$configuration/etc/rosemary/cmdline"
check [ "$(sudo sha256sum "$P/dev/disk/by-partlabel/boot_a")" = "$boot_before" ]
snapshot=$(ls -d "$VEYRUNE_PRIVATE"/recovery/snapshots/*)
(cd "$snapshot" && sha256sum --quiet -c SHA256SUMS) || fail "snapshot checksums"
check cmp "$snapshot/boot_a-partition.img" <(sudo cat "$P/dev/disk/by-partlabel/boot_a")
tar -xzOf "$snapshot/etc.tar.gz" etc/rosemary/cmdline | grep 'handcopied=1' >/dev/null || fail "/etc not saved first"
tar -xzOf "$snapshot/overwritten-files.tar.gz" usr/sbin/rosemary-boot-update | grep hand-copied >/dev/null ||
  fail "replaced files not saved"
tar -tzf "$snapshot/kernel-files.tar.gz" | grep "^usr/lib/modules/$release/" >/dev/null || fail "modules not saved"

case="flash: check only"
run "$ROOT/Installer/Flash.sh" "$image" boot_a=boot.img userdata=userdata.img
check [ "$status" -eq 0 ]
said "Nothing was written"
run "$ROOT/Installer/Flash.sh" "$snapshot" boot_a=boot_a-partition.img
check [ "$status" -eq 0 ]
check [ ! -e "$W/fastboot.log" ]

case="flash: refusals"
for refused in "nvram=boot.img --write" "boot_b=boot.img --write" "boot_a=userdata.img --write" \
  "userdata=boot.img --write --erase-userdata" "userdata=userdata.img --write" "boot_a=../boot.img --write"; do
  read -ra arguments <<<"$refused"
  run "$ROOT/Installer/Flash.sh" "$image" "${arguments[@]}"
  check [ "$status" -ne 0 ]
done
PRODUCT=other run "$ROOT/Installer/Flash.sh" "$image" boot_a=boot.img --write
check [ "$status" -ne 0 ]
said "product is 'other'"
check [ ! -e "$W/fastboot.log" ]

case="flash: write"
run "$ROOT/Installer/Flash.sh" "$image" boot_a=testboot.img userdata=userdata.img --write --erase-userdata
check [ "$status" -eq 0 ]
check [ "$(cat "$W/fastboot.log")" = "flash userdata $image/userdata.img
flash boot_a $image/testboot.img
reboot" ]
echo "OK: Installer"
