<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# Veyrune

A Debian 13 (arm64) distribution for mobile devices, running natively on the
Redmi Note 10S (`rosemary`). No Android userspace.

## Layout

| Path | Contents |
|---|---|
| `Kernel/Mt6785/` | pinned kernel source and patches |
| `Devices/Xiaomi/Rosemary/` | device manifest, firmware list, kernel config fragment, device support files, test boot system |
| `Base/Packages/` | packages of the Debian base system |
| `System/Foundation/` | shared C++: errors, resource ownership, GLib main loop |
| `System/Services/` | one object per system capability, authentication and first-run setup; no graphics |
| `System/Graphics/` | the wlroots compositor: outputs, input, application windows, Skia layers |
| `System/Interface/` | components, layout, typography, theme, animation, presentation and icons |
| `System/UI/` | the screens and the root presentation that composes them |
| `Resources/` | pin of the Vetrio release |
| `Toolchain/` | pinned kernel host tools, Debian sysroot and C++ compiler |
| `Build/` | build scripts run by GitHub Actions |
| `Packaging/` | Debian packaging of the `veyrune*` packages and the system integration files |
| `Installer/` | scripts that run on the host: snapshot, update, migrate, provision, flash |
| `Tests/` | tests and device check scripts |
| `Documentation/Hardware.md` | hardware capabilities, access and recovery |
| `Documentation/Sources.md` | external sources, their revisions and licences |

## The system

`greetd` starts `veyrune --greeter` as `_greetd`, which shows the lock screen, or
the setup assistant when there is no account. After sign-in it starts `veyrune`
as the user. That one process is the compositor and the whole interface:

- Lock screen (swipe up for the separate password screen), home, status bar,
  quick settings, notifications, volume panel,
  power menu, on-screen keyboard.
- Settings and Terminal. The shell runs in a process of its own, as the user.
- Applications are maximized below the status bar, which holds the close control.
  There is no application switcher and no system gesture.

Locking is the compositor's own state: while locked, applications are neither
shown nor given input. If the process ends, so does the session, and `greetd`
asks for the password again. A short press of the power key locks and turns the
screen off; a long press opens the power menu.

First-run setup makes its changes in a root service (`veyrune-setup`), reached
over a socket that only the login screen's user can open, and only until setup
is complete. A system that already has an account is not set up again.

### Limitations

- On the phone only the login screen has been checked; a signed-in session has
  not.
- The on-screen keyboard types ASCII only, and Veyrune's own screens are in
  English.
- X11 applications do not run; there is no Xwayland.
- Bluetooth pairing, brightness control and audio routing are unverified on the
  device (`Documentation/Hardware.md`). There is no control for the flashlight,
  vibration or screen rotation.

## Build

Everything is built in GitHub Actions by `.github/workflows/veyrune.yml`,
natively on arm64, from the scripts in `Build/`:

| Job | Does |
|---|---|
| `checks` | formatting (`.clang-format` for C++), shell lint, device boundary, private files, action pins |
| `kernel` | kernel package, DTB and config; cached on its inputs |
| `packages` | device support, icon and `veyrune` packages from a Debian snapshot, cached on their inputs; their installation into a clean root; the tests and the C++ build; the screens of the system on a headless compositor (`interface-reference` artifact) |
| `image` | root file system with Veyrune; `boot.img`, `userdata.img` and `testboot.img`; checks of the images and the Installer |
| `publish` | a GitHub release, only for a manual run with `release` set |

A successful run has two artifacts, each with `SHA256SUMS`, `SOURCES` and
`device.env` (the device profile the Installer reads):

| Artifact | Contents |
|---|---|
| `veyrune-packages` | kernel, device, `veyrune-vetrio` and `veyrune` packages, kernel config, DTB, package manifest |
| `veyrune-image` | `boot.img`, `userdata.img` (Android sparse ext4), `testboot.img`, `Firmware.list` |

The image holds Debian, kernel, device support and Veyrune, without firmware, SSH
key or account. It has not been booted on a phone.

## Installer

The scripts run on macOS with `gh`, `ssh`, `python3` and `fastboot`. Each takes a
directory with a downloaded artifact, or a run number to download it:

    gh run download RUN_ID -n veyrune-packages -D out/packages
    gh run download RUN_ID -n veyrune-image -D out/image

`VEYRUNE_PHONE` sets the phone's address; the default is the USB link,
`172.16.42.1`.

### Update an installed phone

    Installer/Deploy.sh out/packages                  # differences and APT plan only
    Installer/Deploy.sh out/packages --apply          # snapshot, then install
    Installer/Deploy.sh out/packages --boot --apply   # with the kernel

Without `--boot` the kernel package is left out. A plan that removes a package
not declared with `--remove NAME` stops the deployment (`rosemary-device`, which
the device package replaces, is declared). The first installation of the device
package takes over files that were copied to the phone by hand and replaces their
contents; later upgrades keep locally modified configuration. Nothing is rebooted.

Without `--boot`, a plan that installs anything not in the artifact also stops,
since such a package could rebuild the boot image, and the message lists those
packages. When the new packages need Debian packages that the phone lacks, check
and install them first, then deploy again:

    apt-get -s install --no-remove NAMES      # on the phone: read the plan
    apt-get install --no-remove NAMES

### Move an installed phone to Veyrune

First install the Debian packages that Veyrune needs and the phone lacks, on the
phone (see `Depends` in `Packaging/veyrune/debian/control`):

    apt-get update
    apt-get -s install --no-remove NAMES      # read the plan
    apt-get install --no-remove NAMES

Then, from the host:

    old="--remove veyrune-shell --remove veyrune-session"
    Installer/Deploy.sh out/packages $old             # differences and APT plan only
    Installer/Deploy.sh out/packages $old --apply     # installs Veyrune
    Installer/Migrate.sh out/packages                 # plan only
    Installer/Migrate.sh out/packages --apply         # removes the earlier environments

Without `--boot` the phone's kernel and boot partition stay as they are. If
`Deploy.sh` refuses because a package would rebuild the boot image, read its
message before adding `--boot`.

`Migrate.sh` makes `greetd` the display manager and purges Cutefish, Glacier,
`phoc`, Squeekboard and the earlier Veyrune packages. It keeps accounts and home
directories. It takes a snapshot first and reboots nothing. An account that
exists already signs in on the lock screen.

`Installer/Snapshot.sh out/packages` saves a snapshot on its own, under
`private/recovery/snapshots/`, with the restore commands in `RESTORE.txt`.

### New installation

This erases `userdata`. Hold Power + Volume Down for Fastboot, then:

    Installer/Flash.sh out/image boot_a=boot.img userdata=userdata.img
    Installer/Flash.sh out/image boot_a=boot.img userdata=userdata.img --write --erase-userdata
    Installer/Provision.sh out/image

The first command only checks. `Flash.sh` writes `boot_a` and `userdata` and no
other partition. `Provision.sh` sends the SSH public key over the USB cable to a
socket that exists only until the phone has a key, copies the firmware, factory
records and account over SSH, compares them with `Firmware.list` and reboots.
Until then, whoever controls the USB cable can set the key; they could also flash
the unlocked phone.

## Private inputs

`private/` is ignored by git and must be backed up separately: partition backups
and recovery snapshots, the SSH key pair `dev_ed25519`, vendor firmware in
`firmware/vendor/`, factory device records in `firmware/device/` and an optional
`account` file (`name:hash`, hash from `openssl passwd -6`) for a user account.
`Devices/Xiaomi/Rosemary/Firmware.list` names the firmware and records. CI never
reads them; `Provision.sh` copies them to the phone.

## Licences

Original code is under the BSD 3-Clause licence (`LICENSE`). The kernel patches,
the kernel config fragment and `reboot-mode.c` use the GPL-compatible licences
named in their headers. Upstream sources keep their own licences. The icons in
`veyrune-vetrio` are Vetrio's, under its non-commercial Community License.
