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
| `sources.lock` | pinned kernel, toolchain and Cutefish sources |
| `build/` | build scripts, driven by `make` |
| `kernel/` | config fragment and patches |
| `packages/` | desktop package list, keyboard, compositor patch |
| `device/` | device support files |
| `boot/testboot/` | RAM system used for recovery |
| `installer/` | Fastboot installer |
| `docs/status.md` | install, recovery and hardware support matrix |

## Build

GitHub Actions (`.github/workflows/build.yml`) builds the kernel, packages and
root filesystem natively on arm64 and publishes them to the `build-desktop`
release. Then, on the machine holding `private/`:

    make download          # fetch that build into out/
    make image             # add firmware, SSH key and account
    make verify

The same steps work locally (`make kernel packages rootfs`) on an x86-64 host
with `qemu-user-static`, only much more slowly.

The local side needs `gh`, `sudo`, `zstd`, `img2simg`/`simg2img`.

Cutefish binary packages come from its nightly repository, so two builds made
on different days can differ. Only the compositor source is pinned.

## Private inputs

`private/` is ignored by git and must be backed up separately: partition
backups, vendor firmware, factory device records, the SSH key and an optional
`account` file (`name:hash`, hash from `openssl passwd -6`) for the desktop user.

Built images contain this phone's firmware and records. Do not distribute them.

## Licences

Upstream sources keep their own licences. The keyboard is GPL-2.0-or-later.
The compositor patch follows the upstream compositor's BSD licence.
