<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# Rosemary hardware capabilities

Xiaomi Redmi Note 10S (`rosemary`). Recorded on 29 December 2026.

The evidence comes from the kernel on the phone: `mkukuruza/mt6785-linux` at
`ebedcb90` (Linux 7.4) plus `Kernel/Mt6785/Patches/`, built outside GitHub Actions. Its
configuration differs from the CI configuration only by `CONFIG_CC_CAN_LINK`.
No CI-built kernel or image has booted on the phone, so nothing here is evidence
about CI artifacts.

A capability is Verified only when it was observed on the phone.

## Verified

| Capability | Evidence |
|---|---|
| Boot from internal storage | 5 consecutive reboots, `systemctl` state `running`, no I/O errors |
| Root filesystem (UFS) | 47.9 GB ext4, `dpkg --verify` clean after install |
| Boot image update on the phone | written to `boot_a`, compared and booted |
| `vmodem` regulator kept on | without it the phone hangs at about 31 s; with only it, stable |
| Display | console and Cutefish desktop visible; DSI panel connected at 1080x2400 |
| GPU | `kmscube` on Mali-G76 (Panfrost), OpenGL ES 3.1, in a RAM boot; installed system: `renderD128` uses `panfrost` and is held open by the running Glacier session |
| Touchscreen | top-left tap reads (106,112); corners and vertical swipe register, axes correct |
| Buttons | Volume Up, Volume Down and Power each report press and release. A short Power press is ignored until a desktop handles the key; a long press powers off |
| Vibration | three pulses felt |
| Wi-Fi, factory MAC | connected to a 5 GHz WPA2/WPA3 network, reconnects after reboot, `apt` install and upgrade work |
| SSH over Wi-Fi and USB | Wi-Fi: keeps working after charger unplug. USB network: used to read the system on 29 December 2026 |
| Time sync | `systemd-timesyncd` synchronised |
| Bluetooth discovery | devices found (pairing is unverified) |
| Suspend (s2idle) | 3 of 3 RTC wakeups, Wi-Fi scan works afterwards |
| Charger unplug and battery reporting | gauge and charger report Discharging (about 390 mA) |
| CCI frequency scaling | `devfreq/cci` active on the installed system (it fails in RAM boots) |
| Speaker (bottom) | beeps at -40 and -26 dBFS heard at minimum lineout gain; browser audio heard in the desktop (`Kernel/Mt6785/Patches/0003`) |
| Earpiece | beeps heard clearly (`Kernel/Mt6785/Patches/0002`; it had been given the loudspeaker amplifier profile) |
| Top microphone (capture channel 1, AIN2) | speech recorded and heard back on the earpiece |
| Accelerometer | gravity on one axis (about 9.75 m/s²) |
| Gyroscope | samples read |

## Unverified

| Capability | Evidence so far |
|---|---|
| Headphones and headset jack | not tested; needs a person |
| Bluetooth pairing | discovery only; needs a person |
| Charge current and limits | not tested |
| Thermal limits | not tested |
| Power-off | not tested |
| USB host | not tested |
| Backlight brightness control | no recorded test |
| Camera, NFC, FM radio | not attempted |
| CI-built kernel and images | built, never booted |

## Not working

| Capability | Evidence |
|---|---|
| Bottom microphone (capture channel 0, AIN0) | worked under Android (owner). Barely hears a tone from the speaker beside it; the top microphone is about 18 dB stronger. 50 Hz hum on USB drops by about 29 dB on battery. Preamp registers match the working channel; bias routing and DCC mode match the vendor driver. Cause unknown |
| Cellular modem | disabled with `module_blacklist=rosemary_ccci` |
| Hardware video decoding | none; browsers decode in software |
