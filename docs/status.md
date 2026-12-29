<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# Status

Kernel: `mkukuruza/mt6785-linux` at `ebedcb90` (Linux 7.4) plus `kernel/patches/`.
Userspace: Debian 13 arm64, installed on `userdata`; boot image on `boot_a`.

## Build and install

See `README.md`, then:

    installer/install.sh SERIAL --erase-userdata [core|desktop]

The images built from packages have not yet been flashed and booted.

Needs `private/`, which is not in git: the phone's backups, vendor firmware
(`firmware/vendor`), device records (`firmware/device`: factory Wi-Fi/Bluetooth
addresses from `nvdata`, SCP firmware from `scp_a`) and the development SSH key.
Dump entry 0 of `dtbo_a` to `.temporary/diag/dtbo0.dtbo` to have test images
check the bootloader's overlay merge.

The root filesystem image holds proprietary firmware and device records. Do not
distribute it.

## Access and updates

Over Wi-Fi, use the phone's address with the same key. The driver creates two
station interfaces; the connection may come up on `wlan0` or `wlan1`.

USB network: the phone is `172.16.42.1`, key `private/dev_ed25519`, user `root`.
Installing a kernel package or running `update-initramfs -u` rebuilds the boot
image and writes it to `boot_a` (`rosemary-boot-update`). There is no
previous-kernel fallback: if a new kernel fails, flash a good image from Fastboot.

## Recovery

Hold Power + Volume Down for Fastboot, then
`fastboot flash boot_a out/testboot.img` (system in RAM; it returns to Fastboot
after 10 minutes unless `/run/keep` exists) or `out/boot.img`.

Do not run `fastboot boot`; it crashes this bootloader. Do not switch to slot B;
only `lk_a` has Kaeru.

## Hardware

Verified, unverified and non-working capabilities are recorded in
[Documentation/Hardware.md](../Documentation/Hardware.md).

## Open

- `clk_ignore_unused` and `pd_ignore_unused` are still set, as upstream does.
  They need the same root-cause work as the regulator had.
- Cutefish: login and desktop work by touch. No keyboard pop-up in apps, and
  the menu bar has no battery indicator.

## Desktop and keyboards

`packages/cutefish-compositor/touch-keyboard.patch` adds an on-screen keyboard to
the login and lock screens, and a minimal `zwlr_layer_shell_v1` offered to
`/usr/bin/rosemary-keyboard`. 

`rosemary-keyboard` is a floating PC keyboard on `uinput` ("On-screen Keyboard"
in the launcher). The owner confirmed it works.

`apt` is pinned so upstream does not replace the patched compositor. To update
it, move `CUTEFISH_COMPOSITOR_COMMIT` and `_VERSION` in `sources.lock` and run
`make packages`. A newer upstream toolkit may require this.

## Temporary data

Everything disposable is in `.temporary/`. Host packages added for the build are
listed in `.temporary/diag/host-pkgs-added.txt`; copy it before deleting the
directory.
