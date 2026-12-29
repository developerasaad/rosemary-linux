<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# rosemary-linux

Debian 13 (arm64) with the upstream Cutefish desktop, running natively on the
Redmi Note 10S (rosemary). No Android userspace.

## Layout

| Path | Contents |
|---|---|
| `Kernel/Mt6785/` | pinned kernel source and patches |
| `Devices/Xiaomi/Rosemary/` | device manifest, firmware list, kernel config fragment, device support files, test boot system |
| `Base/Packages/` | packages of the Debian base system |
| `Toolchain/` | pinned kernel host tools and Debian sysroot |
| `Build/` | build scripts run by GitHub Actions |
| `Packaging/` | Debian packaging of the `veyrune-*` packages |
| `Installer/` | host-side deployment scripts |
| `Tests/` | tests and device check scripts |
| `Documentation/Hardware.md` | hardware capabilities, access and recovery |
| `packages/` | desktop package list, keyboard, compositor patch, Glacier packaging |
| `device/desktop/` | Cutefish APT source and pin |

## Build

Everything is built in GitHub Actions. `.github/workflows/build.yml` builds the
kernel, packages and root filesystem natively on arm64 and publishes them to the
`build-desktop` release. Flashable images, which need the firmware and records
in `private/`, are not built by CI yet.

Cutefish binary packages come from its nightly repository, so two builds made
on different days can differ. Only the compositor source is pinned.

## Glacier (in development)

The Nemo Mobile interface, packaged for Debian in `packages/glacier/` from the
commits in `packages/glacier/sources`. It is built only by
`.github/workflows/glacier.yml`. It is not yet verified on the phone and not part
of the images.

    gh run download RUN_ID -n glacier -D out/glacier
    Installer/deploy-glacier.sh              # over USB SSH, installs packages only

On the phone, `rosemary-session try glacier` switches until the next reboot,
`rosemary-session try cutefish` switches back, and `default` instead of `try`
also changes what boots. SSH does not depend on either.

To remove it: `rosemary-session default cutefish`, then
`apt-get remove rosemary-glacier`, delete
`/etc/apt/sources.list.d/rosemary-glacier.list` and `apt-get autoremove`.
`/var/lib/rosemary/packages.before-glacier` lists what was installed before.

## Private inputs

`private/` is ignored by git and must be backed up separately: partition
backups, vendor firmware, factory device records, the SSH key and an optional
`account` file (`name:hash`, hash from `openssl passwd -6`) for the desktop user.
`Devices/Xiaomi/Rosemary/Firmware.list` names the firmware and records.

Images with these files contain this phone's firmware and records. Do not
distribute them.

## Licences

Upstream sources keep their own licences. The keyboard is GPL-2.0-or-later.
The compositor patch follows the upstream compositor's BSD licence.
