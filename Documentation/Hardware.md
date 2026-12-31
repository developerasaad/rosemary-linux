<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# Rosemary hardware capabilities

Xiaomi Redmi Note 10S (`rosemary`). First recorded on 29 December 2026.

Unless a row says otherwise, the tables below come from the earlier kernel:
`mkukuruza/mt6785-linux` at `ebedcb90` (Linux 7.4) plus
`Kernel/Mt6785/Patches/`, built outside GitHub Actions. Its configuration differs
from the CI configuration only by `CONFIG_CC_CAN_LINK`. Since 30 December 2026
the phone runs the CI-built kernel. What was checked on it is under
[Foundation_Gate](#foundation_gate); the other rows have not been rechecked.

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
| Flashlight | the kernel tree declares both MT6360 flash channels (`white:flash-1`, `white:flash-2`), each limited to 37.5 mA in torch mode. At that brightness `white:flash-1` draws about 38 mA more from the battery (median of 27 on/off pairs, 31 December 2026, input current limited to 100 mA); `white:flash-2` and no LED draw nothing measurable. Whether the LED lights has not been seen |
| CI-built `testboot.img` and `userdata` image | built, never booted |
| Key provisioning, flashing and rollback | run in CI against the image's file system. On the phone, `Snapshot.sh` and `Deploy.sh --boot --apply` have run; `Provision.sh`, `Flash.sh` writes and a restore from a snapshot have not |

## Foundation_Gate

30 December 2026, CI run 52617979220 (repository commit `9a1e573`): packages
`linux-image-7.4.0-rosemary` 1798576109 and `veyrune-device-rosemary`
1.0+1798576109, installed with `Installer/Deploy.sh --boot --apply`. Before the
reboot, `dpkg --audit` and `dpkg -V` of both packages reported nothing, and
`boot_a` matched `/boot/rosemary-boot.img`. One reboot was observed.

| Check | Observed |
|---|---|
| Boot of the CI kernel | `/proc/version` names the CI runner as build host; SSH over USB answered 38 s after the reboot command; no Oops, panic, `BUG:` or `WARNING:` in `dmesg` |
| Debian userspace | `systemctl` state `running`, no failed units, `dpkg --audit` empty; `cutefish-dm`, `ssh`, `NetworkManager` and `rosemary-usb-gadget` active |
| Panfrost | `kmscube` renderer `Mali-G76 (Panfrost)`, OpenGL ES 3.1, Mesa 25.0.7; `panfrost-job` interrupts rise; the Cutefish compositor holds `renderD128` |
| Wi-Fi | reconnected after the reboot on 5 GHz; pings to the gateway and `deb.debian.org` through it without loss |
| SSH | over USB and over Wi-Fi |
| Device isolation | `Build/checks.py tree` reports 0 problems; the `checks` job of the run passed |
| Compared with the earlier kernel | same loaded modules; the same two firmware load failures (`rosemary/wifi_mac`, `rosemary/bt_addr`); no new error-priority journal message |
| Sound | card `mt6785_mt6359` registered; playback and capture not tested |
| Bluetooth | `hci0` powered; a scan found a device; pairing not tested |
| Battery | gauge reports capacity, voltage, current and temperature; charging over USB |
| Display and backlight | DSI connected at 1080x2400; backlight device present; the picture and brightness control were not checked |
| Touchscreen | `ft3418_ts` input device registered; touch not tested |
| Sensors | accelerometer reads about 9.7 m/s² in total at rest; gyroscope samples read |

Buttons, vibration, suspend and audio output were not rechecked.

## Not working

| Capability | Evidence |
|---|---|
| Bottom microphone (capture channel 0, AIN0) | worked under Android (owner). Barely hears a tone from the speaker beside it; the top microphone is about 18 dB stronger. 50 Hz hum on USB drops by about 29 dB on battery. Preamp registers match the working channel; bias routing and DCC mode match the vendor driver. Cause unknown |
| Cellular modem | disabled with `module_blacklist=rosemary_ccci` |
| Hardware video decoding | none; browsers decode in software |

## Access and updates

Userspace is Debian 13 arm64 on `userdata`; the boot image is on `boot_a`.

Over Wi-Fi, use the phone's address with the key `private/dev_ed25519`, user
`root`. The driver creates two station interfaces; the connection may come up on
`wlan0` or `wlan1`. Over USB the phone is `172.16.42.1`.

Installing a kernel package or running `update-initramfs -u` rebuilds the boot
image and writes it to `boot_a` (`rosemary-boot-update`). If that fails, the
package operation fails and `journalctl -t rosemary-boot-update` gives the cause.
There is no previous-kernel fallback: if a new kernel does not boot, flash a
saved image from Fastboot.

## Recovery

Never run `fastboot boot`; it crashes this bootloader. Never switch to slot B;
only `lk_a` has Kaeru.

Hold Power + Volume Down for Fastboot, then flash the saved working boot image:

    fastboot flash boot_a private/recovery/boot/rosemary-boot.img
    fastboot reboot

`private/recovery/README.md`, which is not in Git, lists the device checks to
make first. It also restores the kernel modules, which a newer kernel package
with the same release name (`7.4.0-rosemary`) overwrites.

`Installer/Snapshot.sh` saves further recovery sets under
`private/recovery/snapshots/`, each with its restore commands in `RESTORE.txt`.

The CI `testboot.img`, flashed to `boot_a` the same way, starts a system in RAM
that returns to Fastboot after 10 minutes unless `/run/keep` exists. It holds no
SSH key: run `Installer/Provision.sh --key-only` over the USB cable, then connect
as `root@172.16.42.1`. Neither this image nor the key transfer has been run on
the phone. Until it has, the fallback that was built with the key is the earlier
`out/testboot.img` on the Mac, where one is still kept.

## Open

- `clk_ignore_unused` and `pd_ignore_unused` are still set, as upstream does.
  They need the same root-cause work as the regulator had.
- Cutefish: login and desktop work by touch. No keyboard pop-up in apps, and
  the menu bar has no battery indicator.

- The first installation of the device package left `*.dpkg-old` copies of the
  hand-copied configuration files under `/etc`. The initramfs also runs
  `scripts/local-top/rosemary-root.dpkg-old`; it differs from the current script
  only in comments.

## Sign-in handoff
Read-only checks on 31 December 2026 (journal of boot 00:30:54), with the phone running
Veyrune 1.0 (`veyrune 1.0+1798654520`). The phone still had `chromium`, `qt6-wayland`,
`xdg-desktop-portal-gtk`, `evtest`, `libdrm-tests` and `kmscube` installed.
| Time | Event (logind session, process) |
|---|---|
| 00:52:11.70 | greetd opens the greeter's session (session 21, `_greetd`) |
| 00:52:11.82 | the `systemd --user` manager of `_greetd` starts (session 22, not a graphical session) |
| 00:52:18.31 | password accepted |
| 00:52:18.45 | greeter's session closed (session 21 removed): the greeter has exited |
| 00:52:18.47 | user's session opens (session 23) |
| 00:52:18.72 | the user's `veyrune` reports its GPU |
| 00:52:28.59 | `user@107.service` stops and session 22 goes, after systemd's usual stop delay |

The greeter exits before the user's session starts. For at least 0.27 s, from 00:52:18.45
to 00:52:18.72, no compositor drew the display, and the user's first frame comes later
still. The journal does not record what the panel showed in that time.

Read on the running phone the same day: `/dev/vcs7`, the text of the terminal that greetd
and the compositor use, was empty, so falling back to the framebuffer console in that gap
would show a blank screen with a cursor, not command output. `/dev/vcs1` held Wi-Fi driver
messages and DRM warnings, which the panel shows during boot until greetd switches to VT 7.
The device package adds `quiet vt.global_cursor_default=0` to the command line, which
hides the cursor and systemd's status lines during boot.

The cause of the black screen is the kernel console: as a compositor exits, the console puts
its own framebuffer, black on a quiet boot, on the display. It does so by two ways. It pans
its framebuffer in while it is bound (`drm_fb_helper_pan_display`, which does not look at
`fbdev_emulation`), and the kernel restores it as the display's last user goes (which does).

Read from `/sys/kernel/debug/dri/*/state` while the login screen's compositor exited and
the next one started, on 31 December 2026:

| `fbdev_emulation` | console | framebuffer on the display in between |
|---|---|---|
| `N` | bound | the console's |
| `Y` | unbound | the console's (3 of 3) |
| `N` | unbound | the last frame of the compositor that exited (2 of 2) |

`veyrune-console` therefore unbinds the console and turns emulation off while `greetd`
runs. The compositor also keeps the last frame until the interface of the new session has
drawn. No full mode change was logged during the handoff.

## Installed sessions

As of 31 December 2026 the phone runs Veyrune with `greetd`. Read-only checks found no
Cutefish, Glacier, Phoc or Squeekboard packages, APT sources or diversions, so
`Installer/Migrate.sh` has been run.
