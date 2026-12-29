<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# External sources

What the build takes from others, at which revision and under which licence. The
file in the last column holds the pin; change both together.

## Pinned inputs

| Input | Revision | Licence | Pinned in |
|---|---|---|---|
| Linux kernel, [mkukuruza/mt6785-linux](https://github.com/mkukuruza/mt6785-linux) | `ebedcb90c6799a9fd3d952d3be14a0125044514d` (tag `v0.4.0`, Linux 7.4) | GPL-2.0-only WITH Linux-syscall-note | `Kernel/Mt6785/Source.lock` |
| Kernel toolchain, [kernel.org LLVM and Rust](https://mirrors.edge.kernel.org/pub/tools/llvm/rust/files) | `llvm-23.1.7-rust-1.100.1-aarch64`, checked by SHA-256 | LLVM: Apache-2.0 WITH LLVM-exception; Rust: MIT OR Apache-2.0 | `Toolchain/Kernel.lock` |
| [bindgen-cli](https://github.com/rust-lang/rust-bindgen) | 0.72.1 | BSD-3-Clause | `Toolchain/Kernel.lock` |
| Debian 13 arm64 build roots, [snapshot.debian.org](https://snapshot.debian.org) | `20261229T000000Z` | per package, in `/usr/share/doc/PACKAGE/copyright` | `Toolchain/Sysroots/Trixie.lock` |
| [actions/checkout](https://github.com/actions/checkout) | `3d3c42e5aac5ba805825da76410c181273ba90b1` (v7.0.1) | MIT | `.github/workflows/veyrune.yml` |
| [actions/cache](https://github.com/actions/cache) | `55cc8345863c7cc4c66a329aec7e433d2d1c52a9` (v6.1.0) | MIT | `.github/workflows/veyrune.yml` |
| [actions/upload-artifact](https://github.com/actions/upload-artifact) | `cf430e030ddbb5b0abf93d22962f4752f3646cd9` (v7.0.2) | MIT | `.github/workflows/veyrune.yml` |
| [actions/download-artifact](https://github.com/actions/download-artifact) | `9000827ccba6bdab643e8b6fd33ac0654aef8333` (v8.0.2) | MIT | `.github/workflows/veyrune.yml` |

The C++ code is built and tested with these packages of the Debian snapshot:

| Package | Version | Licence |
|---|---|---|
| `clang-19`, `lld-19` | 19.1.7 | Apache-2.0 WITH LLVM-exception |
| `cmake` | 3.31.6 | BSD-3-Clause |
| `ninja-build` | 1.12.1 | Apache-2.0 |
| `libglib2.0-dev` | 2.84.4 | LGPL-2.1-or-later |
| `libgtest-dev` ([GoogleTest](https://github.com/google/googletest)) | 1.16.0 | BSD-3-Clause |
| `librapidcheck-dev` ([RapidCheck](https://github.com/emil-e/rapidcheck)) | 0~1048-a5724ea | BSD-2-Clause |

The images are assembled from the current Debian 13 archive, which is not pinned.
Each image artifact lists its packages and versions in `rootfs-core.manifest`.

## Reused code

| Source | Used as | Licence |
|---|---|---|
| Files of the pinned kernel tree | changed by the patches in `Kernel/Mt6785/Patches/` | stated in each file and patch header |
| `tools/audio-ucm/` of the pinned kernel tree | the ALSA use-case profile in `veyrune-device-rosemary`, changed by patch `0003` | GPL-2.0-only WITH Linux-syscall-note, from the tree's `COPYING`; the files carry no notice |
