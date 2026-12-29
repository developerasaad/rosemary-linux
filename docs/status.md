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

## Verified on this phone

| Item | Evidence |
|---|---|
| Boot from internal storage | 5 consecutive reboots, `running`, no I/O errors |
| Root filesystem | 47.9 GB ext4, `dpkg --verify` clean after install |
| Boot image update on the phone | written, compared, and booted |
| `vmodem` must stay on | without it the phone hangs at ~31 s; with only it, stable |
| GPU | `kmscube`: Mali-G76 (Panfrost), OpenGL ES 3.1 (RAM boot) |
| Wi-Fi, factory MAC | connected to a 5 GHz WPA2/WPA3 network, reconnects after reboot, `apt` install and upgrade work |
| Time sync | `systemd-timesyncd` synchronised |
| Bluetooth discovery | devices found; not yet paired |
| Suspend (s2idle) | 3 of 3 RTC wakeups, Wi-Fi scan works afterwards |
| Accelerometer | gravity on one axis (about 9.75 m/s²) |
| Display | console and Cutefish desktop visible |
| Vibration | three pulses felt |
| Buttons | Volume Up, Volume Down and Power each report press and release |
| Touchscreen | top-left tap reads (106,112); corners and vertical swipe register, axes correct |
| Speaker in the desktop | owner heard browser audio after `kernel/patches/0003` |
| Speaker (bottom) | beeps at -40 and -26 dBFS heard at minimum lineout gain |
| Earpiece | beeps heard clearly after `kernel/patches/0002` (it had been given the loudspeaker amplifier profile) |
| Charger unplug | gauge and charger report Discharging (about 390 mA), SSH over Wi-Fi keeps working |
| Gyroscope | samples read |
| CCI frequency scaling | `devfreq/cci` active (the failure seen in RAM boots does not occur installed) |
| Top microphone (capture channel 1, AIN2) | speech recorded and heard back on the earpiece |
| Bottom microphone (capture channel 0, AIN0) | **does not work**: worked under Android (owner). Barely hears the tone from the speaker beside it (top mic is about 18 dB stronger). 50 Hz hum on USB drops by about 29 dB on battery. Preamp registers match the working channel; bias routing and DCC mode match the vendor driver. Cause unknown |

## Open

- Needs a person: headphones and
  headset jack, Bluetooth pairing.
- A short power button press is ignored (long press powers off) until a desktop
  handles the key.
- Charge current and limits, thermal limits, power-off and USB host are untested.
- `clk_ignore_unused` and `pd_ignore_unused` are still set, as upstream does.
  They need the same root-cause work as the regulator had.
- Modem is disabled (`module_blacklist=rosemary_ccci`).
- Cutefish: login and desktop work by touch. No keyboard pop-up in apps, and
  the menu bar has no battery indicator.
- No hardware video decoding; browsers decode in software.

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
